#include "test_framework.h"

#include "tools/input/VirtualKey.h"

#include <string>

using namespace dvb::tools::input;

TEST_CASE("Fallout 4 translation maps scan codes to virtual keys")
{
	const auto w = VirtualKeyEngineButtonOf(ResolveKeyboardKey("w")->scancode);
	CHECK(w.has_value());
	CHECK(w->id == 0x57);
	CHECK(std::string(w->codeDomain) == "virtualKey");

	CHECK(VirtualKeyEngineButtonOf(ResolveKeyboardKey("tab")->scancode)->id == 0x09);
	// Extended keys carry DirectInput's 0x80 bit.
	CHECK(VirtualKeyEngineButtonOf(ResolveKeyboardKey("up")->scancode)->id == 0x26);
	CHECK(!VirtualKeyEngineButtonOf(0xAA).has_value());
	CHECK(VirtualKeyEngineButtonOf(kMouseCodeBase + 1)->device == EngineDevice::kMouse);
}
