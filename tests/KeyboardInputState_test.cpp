#include "test_framework.h"

#include "tools/input/KeyboardInputState.h"

using namespace dvb::tools::input;

TEST_CASE("keyboard catalog resolves canonical names aliases and raw scan codes")
{
	const auto pageUp = ResolveKeyboardKey("Page-Up");
	CHECK(pageUp.has_value());
	CHECK(pageUp->name == "pageUp");
	CHECK(pageUp->scancode == 0xC9);

	const auto minus = ResolveKeyboardKey("-");
	CHECK(minus.has_value());
	CHECK(minus->name == "minus");

	const auto raw = ResolveKeyboardKey(0xAA);
	CHECK(raw.has_value());
	CHECK(raw->name == "scancode-170");
	CHECK(!ResolveKeyboardKey(0).has_value());
	CHECK(!ResolveKeyboardKey("not-a-key").has_value());
}

TEST_CASE("keyboard lease ownership conflicts and generations stay exact")
{
	KeyboardLeaseTable leases;
	const auto         key = *ResolveKeyboardKey("leftShift");

	const auto first = leases.Acquire(key, "owner-a", 1000, 500);
	CHECK(first.status == KeyboardAcquireStatus::kAcquired);
	CHECK(first.lease.generation != 0);

	const auto same = leases.Acquire(key, "owner-a", 1100, 900);
	CHECK(same.status == KeyboardAcquireStatus::kAlreadyOwned);
	CHECK(same.lease.generation == first.lease.generation);
	CHECK(same.lease.expiresAtMs == first.lease.expiresAtMs);

	const auto conflict = leases.Acquire(key, "owner-b", 1200, 500);
	CHECK(conflict.status == KeyboardAcquireStatus::kConflict);
	CHECK(!leases.RemoveExact(key.scancode, first.lease.generation + 1).has_value());
	CHECK(leases.Find(key.scancode).has_value());
	CHECK(leases.RemoveExact(key.scancode, first.lease.generation).has_value());

	const auto second = leases.Acquire(key, "owner-b", 2000, 500);
	CHECK(second.status == KeyboardAcquireStatus::kAcquired);
	CHECK(second.lease.generation > first.lease.generation);
}

TEST_CASE("keyboard lease expiration is bounded and non-destructive")
{
	KeyboardLeaseTable leases;
	const auto         a = leases.Acquire(*ResolveKeyboardKey("a"), "owner", 1000, 100);
	const auto         b = leases.Acquire(*ResolveKeyboardKey("b"), "owner", 1000, 300);
	CHECK(a.status == KeyboardAcquireStatus::kAcquired);
	CHECK(b.status == KeyboardAcquireStatus::kAcquired);

	const auto early = leases.Expired(1099);
	CHECK(early.empty());
	const auto expired = leases.Expired(1100);
	CHECK(expired.size() == 1);
	CHECK(expired.front().key.name == "a");
	CHECK(leases.Size() == 2);
}

TEST_CASE("mouse buttons resolve above the scancode range, by code and by name")
{
	const auto left = ResolveKeyboardKey(0x100);
	CHECK(left.has_value());
	CHECK(left->name == "mouseLeft");
	const auto right = ResolveKeyboardKey("rmb");
	CHECK(right.has_value());
	CHECK(right->scancode == 0x101);
	CHECK(ResolveKeyboardKey("mouse middle")->scancode == 0x102);
	CHECK(!ResolveKeyboardKey(0x103).has_value());
}

TEST_CASE("a mouse button holds its own lease, apart from the key with the same engine id")
{
	KeyboardLeaseTable leases;
	const auto         mouse = *ResolveKeyboardKey("mouseLeft");
	const auto         first = leases.Acquire(mouse, "owner-a", 1000, 500);
	CHECK(first.status == KeyboardAcquireStatus::kAcquired);
	CHECK(leases.Acquire(mouse, "owner-b", 1100, 500).status == KeyboardAcquireStatus::kConflict);
	CHECK(leases.Acquire(*ResolveKeyboardKey(0x01), "owner-b", 1100, 500).status ==
		  KeyboardAcquireStatus::kAcquired);
	CHECK(leases.Size() == 2);
}

TEST_CASE("an injected key presses once at 0 secs then repeats and releases with its held time")
{
	InjectedButtons buttons;
	buttons.Press(0x11);

	auto events = buttons.Poll(0.016F);
	CHECK(events.size() == 1);
	if (events.size() == 1)
	{
		CHECK(events[0].code == 0x11);
		CHECK(events[0].value == 1.0F);
		CHECK(events[0].heldSecs == 0.0F);
	}

	// Handlers read the current poll only, so a hold repeats every poll.
	(void)buttons.Poll(0.016F);
	events = buttons.Poll(0.016F);
	CHECK(events.size() == 1);
	if (events.size() == 1)
	{
		CHECK(events[0].value == 1.0F);
		CHECK(events[0].heldSecs > 0.031F && events[0].heldSecs < 0.033F);
	}

	buttons.Release(0x11);
	events = buttons.Poll(0.016F);
	CHECK(events.size() == 1);
	if (events.size() == 1)
	{
		CHECK(events[0].value == 0.0F);
		CHECK(events[0].heldSecs > 0.031F && events[0].heldSecs < 0.033F);
	}
	CHECK(buttons.Empty());
	CHECK(buttons.Poll(0.016F).empty());
}

TEST_CASE("a tap released before any poll still reaches the engine as a press then a release")
{
	InjectedButtons buttons;
	buttons.Press(0x100);
	buttons.Release(0x100);

	auto events = buttons.Poll(0.0F);
	CHECK(events.size() == 1);
	if (events.size() == 1)
		CHECK(events[0].value == 1.0F);

	// A frozen poll delta must not turn the release into another press.
	events = buttons.Poll(0.0F);
	CHECK(events.size() == 1);
	if (events.size() == 1)
	{
		CHECK(events[0].value == 0.0F);
		CHECK(events[0].heldSecs > 0.0F);
	}
	CHECK(buttons.Empty());
}
