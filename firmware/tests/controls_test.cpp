#include "suites.hpp"

#include "controls/controls.hpp"

#include <cassert>

namespace mizunagi::tests {
namespace {

void button_test()
{
    DebouncedButton button;
    assert(!button.pressed(true, 0xfffffff0));
    assert(!button.pressed(false, 0xfffffff5));
    assert(!button.pressed(true, 0xfffffffa));
    assert(!button.pressed(true, 13));
    assert(button.pressed(true, 14));
    assert(!button.pressed(true, 100));
    assert(!button.pressed(false, 102));
    assert(!button.pressed(false, 122));
    assert(!button.pressed(true, 123));
    assert(button.pressed(true, 143));
    assert(!button.pressed(false, 150, false));
    assert(!button.pressed(true, 170, false));
    assert(!button.pressed(true, 190));
    assert(!button.pressed(true, 220));
    assert(!button.pressed(false, 221));
    assert(!button.pressed(false, 241));
    assert(!button.pressed(true, 242));
    assert(button.pressed(true, 262));
}

void jack_wrap_test()
{
    JackDetect jack;
    jack.edge(0xfffffff5u);
    assert(!jack.confirmed(true, 8));
    assert(jack.confirmed(true, 9));
    assert(jack.confirmed(true, 0x80000009u));
    assert(jack.confirmed(true, 8)); // After another wrap, insertion stays latched.
    jack.edge(10);
    assert(!jack.confirmed(false, 10));
    jack.edge(11);
    assert(!jack.confirmed(true, 30));
    assert(jack.confirmed(true, 31));
}

} // namespace

void test_controls()
{
    button_test();
    jack_wrap_test();
}

} // namespace mizunagi::tests
