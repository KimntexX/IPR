#include "../src/detect/GuideRefinement.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using Byte = std::uint8_t;

std::vector<Byte> read(const char *path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    if (length < 0)
        throw std::runtime_error("Cannot open probe input");
    std::vector<Byte> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Cannot read probe input");
    return bytes;
}

void check(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void selfTest()
{
    constexpr int width = 64, height = 32;
    std::vector<Byte> guide(width * height);
    std::vector<Byte> rgb(guide.size() * 3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int pixel = y * width + x;
            guide[pixel] = x >= 30;
            std::fill_n(rgb.data() + 3 * pixel, 3, Byte(x >= 32 ? 230 : 10));
        }
    }
    GuideRefinement::Input input{rgb.data(), rgb.size(), guide.data(), guide.size(), width, height};
    const auto result = GuideRefinement::refine(input);
    check(result.status == GuideRefinement::Status::Completed && result.mask.size() == guide.size(), "Edge refinement failed");
    check(result.mask[31] == 0 && result.mask[33] == 1, "The mask missed the actual edge");
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (x < 18 || x >= 42)
                check(result.mask[y * width + x] == guide[y * width + x], "Edit outside contour band");
        }
    }
    int polls = 0;
    const auto cancelled = GuideRefinement::refine(input, [&] { return ++polls > 50; });
    check(cancelled.status == GuideRefinement::Status::Cancelled && cancelled.mask.empty(), "Partial mask after cancellation");
    --input.rgbBytes;
    check(GuideRefinement::refine(input).status == GuideRefinement::Status::InvalidInput, "Short RGB accepted");
    ++input.rgbBytes;
    guide[0] = 128;
    check(GuideRefinement::refine(input).status == GuideRefinement::Status::InvalidInput, "Invalid guide label accepted");
    std::fill(guide.begin(), guide.end(), 0);
    check(GuideRefinement::refine(input).mask == guide, "Empty guide was modified");
}

} // namespace

int main(int argc, char **argv)
{
    try {
        if (argc == 2 && std::string(argv[1]) == "--self-test") {
            selfTest();
            return 0;
        }
        if (argc != 6)
            throw std::runtime_error("Expected width height RGB8 mask01 output01");
        const auto rgb = read(argv[3]), guide = read(argv[4]);
        const GuideRefinement::Input input{rgb.data(), rgb.size(), guide.data(), guide.size(),
                                          std::stoi(argv[1]), std::stoi(argv[2])};
        const auto started = std::chrono::steady_clock::now();
        const auto result = GuideRefinement::refine(input);
        const std::chrono::duration<double> duration = std::chrono::steady_clock::now() - started;
        check(result.status == GuideRefinement::Status::Completed, "Refinement failed");
        std::ofstream file(argv[5], std::ios::binary);
        check(static_cast<bool>(file.write(reinterpret_cast<const char *>(result.mask.data()),
                                          static_cast<std::streamsize>(result.mask.size()))), "Cannot write result");
        file.close();
        check(static_cast<bool>(file), "Cannot close result");
        std::cout << duration.count() << '\n';
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
