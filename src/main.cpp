#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct Image {
    int width;
    int height;
    std::vector<unsigned char> pixels;

    unsigned char at(int x, int y) const {
        return pixels[static_cast<std::size_t>(y) * width + x];
    }
};

std::string read_token(std::istream& input) {
    while (true) {
        input >> std::ws;
        if (input.peek() != '#') {
            break;
        }
        input.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    }
    std::string token;
    if (!(input >> token)) {
        throw std::runtime_error("incomplete PGM header");
    }
    return token;
}

int read_number(std::istream& input) {
    const auto token = read_token(input);
    int value{};
    const auto end = token.data() + token.size();
    const auto [position, error] = std::from_chars(token.data(), end, value);
    if (error != std::errc{} || position != end) {
        throw std::runtime_error("invalid number in PGM header");
    }
    return value;
}

Image load_frame(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot open image");
    }
    if (read_token(input) != "P5") {
        throw std::runtime_error("expected binary PGM (P5)");
    }
    const int width = read_number(input);
    const int height = read_number(input);
    const int max_value = read_number(input);
    if (width != 240 || height != 160 || max_value != 255) {
        throw std::runtime_error("expected a 240x160 image with 8-bit pixels");
    }
    const int separator = input.get();
    if (separator == EOF || !std::isspace(static_cast<unsigned char>(separator))) {
        throw std::runtime_error("missing PGM raster separator");
    }
    if (separator == '\r' && input.peek() == '\n') {
        input.get();
    }
    Image frame{width, height, std::vector<unsigned char>(width * height)};
    if (!input.read(reinterpret_cast<char*>(frame.pixels.data()),
                    static_cast<std::streamsize>(frame.pixels.size()))) {
        throw std::runtime_error("truncated PGM raster");
    }
    return frame;
}

enum class Hole { present, missing, glare, uncertain };

// The four positions come from the calibration of a fixed inspection fixture.
constexpr std::array<std::array<int, 2>, 4> nominal_positions{{
    {57, 47}, {183, 47}, {57, 113}, {183, 113}
}};

Hole inspect_position(const Image& frame, int x, int y) {
    int center_sum = 0;
    int center_pixels = 0;
    int reference_sum = 0;
    int reference_pixels = 0;
    int saturated = 0;
    for (int dy = -20; dy <= 20; ++dy) {
        for (int dx = -20; dx <= 20; ++dx) {
            const int distance = dx * dx + dy * dy;
            const int value = frame.at(x + dx, y + dy);
            if (distance <= 8 * 8) {
                center_sum += value;
                ++center_pixels;
                saturated += value >= 245;
            } else if (distance >= 17 * 17 && distance <= 20 * 20) {
                reference_sum += value;
                ++reference_pixels;
            }
        }
    }
    const double center = static_cast<double>(center_sum) / center_pixels;
    const double reference = static_cast<double>(reference_sum) / reference_pixels;
    const double contrast = reference - center;
    if (4 * saturated >= center_pixels) {
        return Hole::glare;
    }
    if (reference < 85 || reference > 240) {
        return Hole::uncertain;
    }
    if (contrast >= 48) {
        return Hole::present;
    }
    if (std::abs(contrast) <= 20) {
        return Hole::missing;
    }
    return Hole::uncertain;
}

struct Verdict {
    std::string decision;
    std::string reason;
    int visible_holes;
};

Verdict inspect(const Image& frame) {
    std::array<Hole, nominal_positions.size()> states{};
    std::transform(nominal_positions.begin(), nominal_positions.end(), states.begin(),
                   [&frame](const auto& point) {
                       return inspect_position(frame, point[0], point[1]);
                   });
    const auto visible = static_cast<int>(std::count(states.begin(), states.end(), Hole::present));
    for (std::size_t index = 0; index < states.size(); ++index) {
        if (states[index] == Hole::glare || states[index] == Hole::uncertain) {
            const auto reason = states[index] == Hole::glare ? "glare_at_" : "uncertain_at_";
            return {"REVIEW", reason + std::to_string(index + 1), visible};
        }
    }
    const auto missing = std::find(states.begin(), states.end(), Hole::missing);
    if (missing != states.end()) {
        return {"REJECT", "missing_hole_at_" + std::to_string(missing - states.begin() + 1), visible};
    }
    return {"PASS", "four_holes_visible", visible};
}

std::string csv_field(const std::string& value) {
    std::string result = "\"";
    for (char character : value) {
        if (character == '"') {
            result += '"';
        }
        result += character;
    }
    return result + '"';
}

int run(const fs::path& directory, const fs::path& report) {
    std::vector<fs::path> paths;
    for (const auto& entry : fs::directory_iterator(directory)) {
        if (entry.is_regular_file() && entry.path().extension() == ".pgm") {
            paths.push_back(entry.path());
        }
    }
    if (paths.empty()) {
        throw std::runtime_error("input directory contains no .pgm frames");
    }
    std::sort(paths.begin(), paths.end());
    if (std::any_of(paths.begin(), paths.end(), [&report](const auto& path) {
            return fs::weakly_canonical(path) == fs::weakly_canonical(report);
        })) {
        throw std::runtime_error("the report path matches an input image");
    }
    std::ofstream output(report);
    if (!output) {
        throw std::runtime_error("cannot open report");
    }
    output << "image,decision,reason,visible_holes,elapsed_us\n";
    std::size_t unreadable = 0;
    for (const auto& path : paths) {
        const auto start = std::chrono::steady_clock::now();
        Verdict verdict;
        try {
            verdict = inspect(load_frame(path));
        } catch (const std::runtime_error& error) {
            std::cerr << path.filename().string() << ": " << error.what() << '\n';
            verdict = {"REVIEW", "unreadable_image", 0};
            ++unreadable;
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start);
        output << csv_field(path.filename().string()) << ',' << verdict.decision << ','
               << verdict.reason << ',' << verdict.visible_holes << ',' << elapsed.count() << '\n';
    }
    output.close();
    if (!output) {
        throw std::runtime_error("cannot write report");
    }
    std::cout << paths.size() << " frames inspected, " << unreadable
              << " unreadable. Report: " << report.string() << '\n';
    return 0;
}

int main(int argc, char** argv) {
    if (argc != 5 || std::string(argv[1]) != "--input" || std::string(argv[3]) != "--output") {
        std::cerr << "Usage: inspect --input <frames-directory> --output <report.csv>\n";
        return 2;
    }
    try {
        return run(argv[2], argv[4]);
    } catch (const std::exception& error) {
        std::cerr << "inspect: " << error.what() << '\n';
        return 1;
    }
}
