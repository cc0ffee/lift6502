#include "image.hpp"
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

Image::Image(std::vector<std::uint8_t> data, std::uint16_t base) : data_(std::move(data)), base_(base) {
    if (data_.empty()) {
        throw std::runtime_error("Image is empty");
    }

    if (base_ + data_.size() > ADDRESS_SPACE) {
        throw std::runtime_error("Image does not fit in the 64KB address space, check --base");
    }
}

Image Image::from_file(const std::string& path, std::uint16_t base) {
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        throw std::runtime_error("Failed to open " + path);
    }

    std::vector<std::uint8_t> data(
        (std::istreambuf_iterator<char>(file)),
        std::istreambuf_iterator<char>()
    );

    return Image(std::move(data), base);
}

bool Image::contains(std::uint16_t addr) const {
    return addr >= base_ && static_cast<std::size_t>(addr - base_) < data_.size();
}

std::optional<std::uint8_t> Image::read(std::uint16_t addr) const {
    if (!contains(addr)) {
        return std::nullopt;
    }

    return data_[addr - base_];
}

std::optional<std::uint16_t> Image::read16(std::uint16_t addr) const {
    const auto low = read(addr);
    const auto high = read(static_cast<std::uint16_t>(addr + 1));

    if (!low || !high) {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(*low | (*high << 8));
}

std::uint16_t Image::default_entry() const {
    return read16(0xFFFC).value_or(base_);
}
