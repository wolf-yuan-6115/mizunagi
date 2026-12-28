#include "suites.hpp"

int main()
{
    mizunagi::tests::test_audio();
    mizunagi::tests::test_analysis();
    mizunagi::tests::test_journal();
    mizunagi::tests::test_equalizer();
    mizunagi::tests::test_controls();
    mizunagi::tests::test_leds();
    mizunagi::tests::test_usb();
    mizunagi::tests::test_streams();
    mizunagi::tests::test_playback();
}
