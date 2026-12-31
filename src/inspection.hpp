#pragma once

#include <cstddef>
#include <string>
#include <vector>

struct Image {
    int width;
    int height;
    std::vector<unsigned char> pixels;

    unsigned char at(int x, int y) const {
        return pixels[static_cast<std::size_t>(y) * width + x];
    }
};

struct Verdict {
    std::string decision;
    std::string reason;
    int visible_holes;
};

Verdict inspect(const Image& frame);
int run_video_cli(int argc, char** argv);
