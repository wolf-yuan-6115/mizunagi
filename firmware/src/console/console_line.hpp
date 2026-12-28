#pragma once

#include <array>
#include <string_view>
#include <utility>

namespace mizunagi {

enum class Command {
    none, invalid, status, dac_info, dac_dump, dac_lock, power_status, usb_status,
    audio_stats, audio_timing, temperature, log_debug, log_info, reboot,
};

class ConsoleLine {
public:
    Command add(char byte)
    {
        if (byte == '\r' || byte == '\n') {
            const auto command = malformed_ ? Command::invalid : parse({bytes_.data(), size_});
            size_ = 0;
            malformed_ = false;
            return command;
        }
        if (size_ == bytes_.size() || ((byte < ' ' || byte > '~') && byte != '\t')) {
            malformed_ = true;
        }
        if (!malformed_) {
            bytes_[size_++] = byte;
        }
        return Command::none;
    }

private:
    static Command parse(std::string_view line)
    {
        const auto start = line.find_first_not_of(" \t");
        if (start == std::string_view::npos) {
            return Command::none;
        }
        line = {line.data() + start, line.find_last_not_of(" \t") - start + 1};
        using std::literals::operator""sv;
        static constexpr std::array names{
            std::pair{"status"sv, Command::status},
            std::pair{"dac info"sv, Command::dac_info},
            std::pair{"dac dump"sv, Command::dac_dump},
            std::pair{"dac lock"sv, Command::dac_lock},
            std::pair{"power status"sv, Command::power_status},
            std::pair{"usb status"sv, Command::usb_status},
            std::pair{"audio stats"sv, Command::audio_stats},
            std::pair{"audio timing"sv, Command::audio_timing},
            std::pair{"temp"sv, Command::temperature},
            std::pair{"log level debug"sv, Command::log_debug},
            std::pair{"log level info"sv, Command::log_info},
            std::pair{"reboot"sv, Command::reboot},
        };
        for (const auto& [name, command] : names) {
            if (line == name) {
                return command;
            }
        }
        return Command::invalid;
    }

    std::array<char, 64> bytes_{};
    std::size_t size_{};
    bool malformed_{};
};

} // namespace mizunagi
