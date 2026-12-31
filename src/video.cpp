#include "inspection.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Microseconds = std::chrono::microseconds;

struct Options {
    fs::path input;
    fs::path output;
    unsigned workers = 0;
    unsigned capacity = 4;
    bool drop_newest = false;
    bool realtime = false;
    unsigned simulated_work_ms = 0;
};

unsigned parse_integer(std::string_view value, unsigned limit, std::string_view field) {
    unsigned number = 0;
    const auto end = value.data() + value.size();
    const auto [position, error] = std::from_chars(value.data(), end, number);
    if (error != std::errc{} || position != end || number > limit) {
        throw std::runtime_error("invalid value for " + std::string(field));
    }
    return number;
}

Options parse_options(int argc, char** argv) {
    Options options;
    if ((argc - 2) % 2 != 0) {
        throw std::runtime_error("video options require a value");
    }
    for (int index = 2; index < argc; index += 2) {
        const std::string_view name = argv[index];
        const std::string_view value = argv[index + 1];
        if (name == "--input") {
            options.input = value;
        } else if (name == "--output") {
            options.output = value;
        } else if (name == "--workers") {
            options.workers = parse_integer(value, 16, name);
        } else if (name == "--queue") {
            options.capacity = parse_integer(value, 256, name);
        } else if (name == "--overflow" && (value == "block" || value == "drop")) {
            options.drop_newest = value == "drop";
        } else if (name == "--pace" && (value == "realtime" || value == "max")) {
            options.realtime = value == "realtime";
        } else if (name == "--simulate-work-ms") {
            options.simulated_work_ms = parse_integer(value, 1000, name);
        } else {
            throw std::runtime_error("unknown video option or value: " + std::string(name));
        }
    }
    if (options.input.empty() || options.output.empty() || options.capacity == 0) {
        throw std::runtime_error("video requires --input <clip.y4m>, --output <report.csv> and a positive --queue");
    }
    if (options.workers == 0 && options.drop_newest) {
        throw std::runtime_error("--overflow drop requires at least one worker");
    }
    return options;
}

class VideoReader {
public:
    explicit VideoReader(const fs::path& path) : input_(path, std::ios::binary) {
        std::string line;
        if (!std::getline(input_, line)) {
            throw std::runtime_error("cannot read Y4M video header");
        }
        std::istringstream tags(line);
        std::string tag;
        if (!(tags >> tag) || tag != "YUV4MPEG2") {
            throw std::runtime_error("expected a YUV4MPEG2 video");
        }
        int width = 0;
        int height = 0;
        bool monochrome = false;
        while (tags >> tag) {
            const std::string_view value = std::string_view(tag).substr(1);
            switch (tag.front()) {
                case 'W': width = static_cast<int>(parse_integer(value, 8192, "Y4M width")); break;
                case 'H': height = static_cast<int>(parse_integer(value, 8192, "Y4M height")); break;
                case 'C': monochrome = value == "mono"; break;
                case 'F': {
                    const auto separator = value.find(':');
                    if (separator == std::string_view::npos) {
                        throw std::runtime_error("invalid Y4M frame rate");
                    }
                    fps_num_ = parse_integer(value.substr(0, separator), 1000000, "Y4M frame rate");
                    fps_den_ = parse_integer(value.substr(separator + 1), 1000000, "Y4M frame rate");
                    break;
                }
                default: break;
            }
        }
        if (width != 240 || height != 160 || !monochrome || fps_num_ == 0 || fps_den_ == 0) {
            throw std::runtime_error("expected a 240x160 Cmono Y4M video with a positive frame rate");
        }
    }

    std::optional<Image> read() {
        std::string line;
        if (!std::getline(input_, line)) {
            if (input_.eof() && !input_.bad()) {
                return std::nullopt;
            }
            throw std::runtime_error("cannot read Y4M frame header");
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line != "FRAME" && !line.starts_with("FRAME ")) {
            throw std::runtime_error("invalid Y4M frame header");
        }
        Image frame{240, 160, std::vector<unsigned char>(240 * 160)};
        if (!input_.read(reinterpret_cast<char*>(frame.pixels.data()),
                         static_cast<std::streamsize>(frame.pixels.size()))) {
            throw std::runtime_error("truncated Y4M frame");
        }
        return frame;
    }

    Clock::duration offset_for(std::size_t index) const {
        return std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(static_cast<double>(index) * fps_den_ / fps_num_));
    }

private:
    std::ifstream input_;
    unsigned fps_num_ = 0;
    unsigned fps_den_ = 0;
};

struct Frame {
    std::size_t index;
    Image image;
    Time arrival;
    Time admitted{};
};

struct Result {
    std::size_t index;
    Time arrival;
    Time admitted;
    Time start;
    Time end;
    std::optional<Verdict> verdict;
};

enum class Admission { accepted, dropped, closed };

class FrameQueue {
public:
    explicit FrameQueue(unsigned capacity) : capacity_(capacity) {}

    Admission submit(Frame&& frame, bool drop_newest) {
        std::unique_lock lock(mutex_);
        if (!drop_newest) {
            changed_.wait(lock, [this] { return closed_ || frames_.size() < capacity_; });
        }
        if (closed_) {
            return Admission::closed;
        }
        if (frames_.size() == capacity_) {
            return Admission::dropped;
        }
        frame.admitted = Clock::now();
        frames_.push_back(std::move(frame));
        peak_ = std::max(peak_, frames_.size());
        changed_.notify_all();
        return Admission::accepted;
    }

    std::optional<Frame> take() {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return closed_ || !frames_.empty(); });
        if (frames_.empty()) {
            return std::nullopt;
        }
        Frame frame = std::move(frames_.front());
        frames_.pop_front();
        changed_.notify_all();
        return frame;
    }

    void close() {
        std::lock_guard lock(mutex_);
        closed_ = true;
        changed_.notify_all();
    }

    std::size_t peak() const {
        return peak_;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Frame> frames_;
    const std::size_t capacity_;
    std::size_t peak_ = 0;
    bool closed_ = false;
};

Result process(const Frame& frame, unsigned simulated_work_ms) {
    const auto start = Clock::now();
    if (simulated_work_ms != 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(simulated_work_ms));
    }
    auto verdict = inspect(frame.image);
    return {frame.index, frame.arrival, frame.admitted, start, Clock::now(), std::move(verdict)};
}

template <typename Dispatch>
void feed(VideoReader& video, Time from, bool realtime, Dispatch dispatch) {
    std::size_t index = 0;
    while (auto image = video.read()) {
        if (realtime) {
            std::this_thread::sleep_until(from + video.offset_for(index));
        }
        Frame frame{index++, std::move(*image), Clock::now()};
        if (!dispatch(std::move(frame))) {
            return;
        }
    }
    if (index == 0) {
        throw std::runtime_error("video contains no frames");
    }
}

std::size_t run_parallel(VideoReader& video, const Options& options, Time from,
                         std::vector<Result>& results) {
    FrameQueue queue(options.capacity);
    std::vector<std::vector<Result>> per_worker(options.workers);
    std::vector<std::exception_ptr> worker_errors(options.workers);
    std::vector<std::jthread> threads;
    threads.reserve(options.workers);
    std::exception_ptr producer_error;
    try {
        for (unsigned index = 0; index < options.workers; ++index) {
            threads.emplace_back([&, index] {
                try {
                    while (auto frame = queue.take()) {
                        per_worker[index].push_back(process(*frame, options.simulated_work_ms));
                    }
                } catch (...) {
                    worker_errors[index] = std::current_exception();
                    queue.close();
                }
            });
        }
        feed(video, from, options.realtime, [&](Frame&& frame) {
            const auto admitted = queue.submit(std::move(frame), options.drop_newest);
            if (admitted == Admission::dropped) {
                results.push_back({frame.index, frame.arrival, {}, {}, Clock::now(), std::nullopt});
            }
            return admitted != Admission::closed;
        });
    } catch (...) {
        producer_error = std::current_exception();
    }
    queue.close();
    threads.clear();
    if (producer_error) {
        std::rethrow_exception(producer_error);
    }
    for (const auto& error : worker_errors) {
        if (error) {
            std::rethrow_exception(error);
        }
    }
    for (auto& worker_results : per_worker) {
        for (auto& result : worker_results) {
            results.push_back(std::move(result));
        }
    }
    std::sort(results.begin(), results.end(),
              [](const Result& a, const Result& b) { return a.index < b.index; });
    return queue.peak();
}

long long micros(Clock::duration duration) {
    return std::chrono::duration_cast<Microseconds>(duration).count();
}

void write_report(const fs::path& path, const std::vector<Result>& results, Time from) {
    std::ofstream output(path);
    if (!output) {
        throw std::runtime_error("cannot open video report");
    }
    output << "frame,status,decision,reason,visible_holes,arrival_us,finished_us,"
              "admission_wait_us,queue_wait_us,processing_us,latency_us\n";
    for (const auto& result : results) {
        output << result.index + 1 << ',';
        if (result.verdict) {
            const auto& verdict = *result.verdict;
            output << "processed," << verdict.decision << ',' << verdict.reason << ','
                   << verdict.visible_holes << ',' << micros(result.arrival - from) << ','
                   << micros(result.end - from) << ',' << micros(result.admitted - result.arrival)
                   << ',' << micros(result.start - result.admitted) << ','
                   << micros(result.end - result.start) << ',' << micros(result.end - result.arrival)
                   << '\n';
        } else {
            output << "dropped,,queue_full,," << micros(result.arrival - from) << ','
                   << micros(result.end - from) << ",,,,\n";
        }
    }
    output.close();
    if (!output) {
        throw std::runtime_error("cannot write video report");
    }
}
}  // namespace

int run_video_cli(int argc, char** argv) {
    const auto options = parse_options(argc, argv);
    if (fs::weakly_canonical(options.input) == fs::weakly_canonical(options.output) ||
        (fs::exists(options.output) && fs::equivalent(options.input, options.output))) {
        throw std::runtime_error("the report path matches the input video");
    }
    VideoReader video(options.input);
    std::vector<Result> results;
    const auto from = Clock::now();
    std::size_t peak = 0;
    if (options.workers == 0) {
        feed(video, from, options.realtime, [&](Frame&& frame) {
            frame.admitted = frame.arrival;
            results.push_back(process(frame, options.simulated_work_ms));
            return true;
        });
    } else {
        peak = run_parallel(video, options, from, results);
    }
    write_report(options.output, results, from);
    const auto processed = std::count_if(results.begin(), results.end(),
                                         [](const Result& result) { return result.verdict.has_value(); });
    std::cout << results.size() << " frames, " << processed << " processed, "
              << results.size() - static_cast<std::size_t>(processed) << " dropped, queue peak "
              << peak << '/' << options.capacity << ". Report: " << options.output.string() << '\n';
    return 0;
}
