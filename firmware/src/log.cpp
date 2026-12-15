#include "log.hpp"

#include "board.hpp"
#include "byte_queue.hpp"
#include "fsl_clock.h"
#include "fsl_iomuxc.h"
#include "fsl_lpuart.h"

#include <algorithm>
#include <string_view>

#define NANOPRINTF_IMPLEMENTATION
#define NANOPRINTF_USE_FIELD_WIDTH_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_PRECISION_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_FLOAT_FORMAT_SPECIFIERS 0
#define NANOPRINTF_USE_LARGE_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_SMALL_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_BINARY_FORMAT_SPECIFIERS 0
#define NANOPRINTF_USE_WRITEBACK_FORMAT_SPECIFIERS 0
#define NANOPRINTF_USE_ALT_FORM_FLAG 1
#include "nanoprintf.h"

namespace mizunagi::logging {
namespace {

ByteQueue<1024> uart_tx;
Level threshold = Level::info;
bool uart_ready;
#if MIZUNAGI_USB_CDC
void (*mirror_sink)(std::span<const char>);
#endif
constexpr std::array level_names{"debug", "info", "warn", "error"};
constexpr std::size_t line_ending_size = 2;

void append_message(Line& line, const char* format, std::va_list args)
{
    const auto capacity = line.bytes.size() - line.size - line_ending_size;
    const auto count = npf_vsnprintf(line.bytes.data() + line.size, capacity + 1, format, args);
    line.size += std::min<std::size_t>(std::max(count, 0), capacity);
    line.bytes[line.size++] = '\r';
    line.bytes[line.size++] = '\n';
}

} // namespace

void initialize()
{
    CLOCK_SetMux(kCLOCK_UartMux, 1); // 24 MHz crystal.
    CLOCK_SetDiv(kCLOCK_UartDiv, 0);
    lpuart_config_t config;
    LPUART_GetDefaultConfig(&config);
    config.baudRate_Bps = 115200;
    config.enableTx = true;
    if (LPUART_Init(LPUART1, &config, 24000000) != kStatus_Success) {
        return;
    }
    IOMUXC_SetPinConfig(IOMUXC_GPIO_10_LPUART1_TXD, IOMUXC_SW_PAD_CTL_PAD_DSE(3));
    IOMUXC_SetPinMux(IOMUXC_GPIO_10_LPUART1_TXD, 0);
    NVIC_SetPriority(LPUART1_IRQn, 15);
    NVIC_EnableIRQ(LPUART1_IRQn);
    uart_ready = true;
}

void set_level(Level level) { threshold = level; }

#if MIZUNAGI_USB_CDC
Line format_reply(const char* format, std::va_list args)
{
    constexpr std::string_view prefix = "> ";
    Line line{};
    std::ranges::copy(prefix, line.bytes.begin());
    line.size = prefix.size();
    append_message(line, format, args);
    return line;
}

void set_mirror(void (*sink)(std::span<const char>)) { mirror_sink = sink; }
#endif

void write(Level level, const char* subsystem, const char* message, ...)
{
    if (level < threshold) {
        return;
    }

    const auto uptime = Board::uptime_milliseconds();
    Line line{};
    const auto capacity = line.bytes.size() - line_ending_size;
    const auto count = npf_snprintf(line.bytes.data(), capacity + 1, "[%5llu.%03lu] %s: [%s] ",
                                    static_cast<unsigned long long>(uptime / 1000),
                                    static_cast<unsigned long>(uptime % 1000), subsystem,
                                    level_names[static_cast<unsigned>(level)]);
    line.size = std::min<std::size_t>(std::max(count, 0), capacity);
    std::va_list args;
    va_start(args, message);
    append_message(line, message, args);
    va_end(args);
    if (uart_ready && uart_tx.write(line.text())) {
        LPUART_EnableInterrupts(LPUART1, kLPUART_TxDataRegEmptyInterruptEnable);
    }
#if MIZUNAGI_USB_CDC
    if (mirror_sink) {
        mirror_sink(line.text());
    }
#endif
}

bool uart_idle()
{
    return !uart_ready || (uart_tx.empty() && (LPUART1->STAT & LPUART_STAT_TC_MASK));
}

extern "C" void LPUART1_IRQHandler()
{
    // Use the FIFO watermark rather than waiting for the wire to finish transmitting.
    for (unsigned slots = 0; slots < 8 && (LPUART1->STAT & LPUART_STAT_TDRE_MASK); ++slots) {
        char byte;
        if (!uart_tx.pop(byte)) {
            LPUART_DisableInterrupts(LPUART1, kLPUART_TxDataRegEmptyInterruptEnable);
            break;
        }
        LPUART_WriteByte(LPUART1, static_cast<std::uint8_t>(byte));
    }
    __DSB();
}

} // namespace mizunagi::logging
