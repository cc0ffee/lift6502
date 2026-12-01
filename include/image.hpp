#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// raw binary and the address it gets mapped to, everything outside of it is unknown to the lifter
class Image {
public:
    static constexpr std::size_t ADDRESS_SPACE = 0x10000;

    Image(std::vector<std::uint8_t> data, std::uint16_t base);
    static Image from_file(const std::string& path, std::uint16_t base);

    bool contains(std::uint16_t addr) const;
    std::optional<std::uint8_t> read(std::uint16_t addr) const;
    std::optional<std::uint16_t> read16(std::uint16_t addr) const;

    // reset vector if the image covers it, otherwise the first byte
    std::uint16_t default_entry() const;

    std::uint16_t base() const { return base_; }
    const std::vector<std::uint8_t>& data() const { return data_; }

private:
    std::vector<std::uint8_t> data_{};
    std::uint16_t base_{0};
};
