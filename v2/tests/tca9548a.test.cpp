// Copyright 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <boost/ut.hpp>

import std;

import hal;
import hal.util;
import hal.expander;
import scatter_span;
import test_expander;

namespace {
// The bus helpers accept the driver, and use its limits
static_assert(hal::i2c_bus_rate<hal::expander::tca9548a>(2'000'000 *
                                                         mp_units::si::hertz) ==
              400'000 * mp_units::si::hertz);
static_assert(hal::i2c_bus_slack<hal::expander::tca9548a>() ==
              std::chrono::nanoseconds(1'000'000));

/// Every test that doesn't check the lock runs in one context
hal::no_op_lock lock;

/**
 * @brief Lock that records each lock and unlock, with how many transactions
 * the bus had seen at that moment
 */
class recording_lock : public hal::basic_lock
{
public:
  explicit recording_lock(test::fake_i2c const& p_i2c)
    : m_i2c(&p_i2c)
  {
  }

  ~recording_lock() = default;

  /// "lock@N" or "unlock@N", where N is the bus's transaction count
  std::vector<std::string> events;

private:
  void driver_lock() override
  {
    events.push_back(std::format("lock@{}", m_i2c->calls.size()));
  }

  void driver_unlock() override
  {
    events.push_back(std::format("unlock@{}", m_i2c->calls.size()));
  }

  test::fake_i2c const* m_i2c;
};

void constructor_test()
{
  using namespace boost::ut;

  "tca9548a() takes the default address and talks to nothing"_test = []() {
    // Setup
    test::fake_i2c i2c;

    // Exercise
    hal::expander::tca9548a mux(i2c, lock);

    // Verify
    expect(that % true == i2c.calls.empty());
  };

  "tca9548a() accepts 0x70 through 0x77"_test = []() {
    // Setup
    test::fake_i2c i2c;

    // Exercise and verify
    for (hal::byte address = 0x70; address <= 0x77; address++) {
      expect(nothrow([&] { hal::expander::tca9548a mux(i2c, lock, address); }));
    }
  };

  "tca9548a() rejects addresses outside 0x70 through 0x77"_test = []() {
    // Setup
    test::fake_i2c i2c;

    // Exercise and verify
    for (hal::byte address : { 0x00, 0x08, 0x48, 0x6F, 0x78, 0x7F }) {
      expect(throws<hal::argument_out_of_domain>(
        [&] { hal::expander::tca9548a mux(i2c, lock, address); }))
        << "address" << static_cast<int>(address);
    }
  };
}

void set_ports_test()
{
  using namespace boost::ut;

  "ports() writes the bitset as one control byte"_test = []() {
    // Setup
    test::fake_i2c i2c;
    hal::expander::tca9548a mux(i2c, lock, 0x72);

    // Exercise
    mux.ports(0b1010'0101);

    // Verify
    expect(that % 1U == i2c.calls.size());
    expect(that % 0x72 == i2c.calls[0].address);
    expect(that % std::vector<hal::byte>{ 0b1010'0101 } ==
           i2c.calls[0].written);
    expect(that % 0U == i2c.calls[0].read_size);
  };

  "ports() with nothing set disconnects every bus"_test = []() {
    // Setup
    test::fake_i2c i2c;
    hal::expander::tca9548a mux(i2c, lock);

    // Exercise
    mux.ports({});

    // Verify
    expect(that % std::vector<hal::byte>{ 0 } == i2c.calls[0].written);
  };

  "ports() throws no_such_device when the mux is missing"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.missing_address = hal::expander::tca9548a::default_address;
    hal::expander::tca9548a mux(i2c, lock);

    // Exercise and verify
    expect(throws<hal::no_such_device>([&] { mux.ports(1); }));
  };
}

void get_ports_status_test()
{
  using namespace boost::ut;

  "ports() reads the control register"_test = []() {
    // Setup
    test::fake_i2c i2c;
    i2c.read_queue = { 0b0001'0010 };
    hal::expander::tca9548a mux(i2c, lock, 0x71);

    // Exercise
    auto const ports = mux.ports();

    // Verify
    expect(that % 0b0001'0010U == ports.to_ulong());
    expect(that % 1U == i2c.calls.size());
    expect(that % 0x71 == i2c.calls[0].address);
    expect(that % true == i2c.calls[0].written.empty());
    expect(that % 1U == i2c.calls[0].read_size);
  };
}

void i2c_adapter_test()
{
  using namespace boost::ut;
  using mux_type = hal::expander::tca9548a;
  using adapter = mux_type::i2c;

  static_assert(std::derived_from<adapter, hal::i2c>);
  static_assert(not std::is_copy_constructible_v<adapter>);
  static_assert(not std::is_move_constructible_v<adapter>);
  static_assert(not std::is_copy_constructible_v<mux_type>);
  static_assert(not std::is_move_constructible_v<mux_type>);

  "adapter reserves ports without touching the bus"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c, lock);

    // Exercise and verify
    {
      adapter first(mux, 0b0000'0011);
      adapter second(mux, 0b1000'0000);
      expect(
        throws<hal::argument_out_of_domain>([&] { adapter empty(mux, 0x00); }));
      expect(throws<hal::device_or_resource_busy>(
        [&] { adapter overlap(mux, 0b0000'0110); }));
      // A rejected acquisition must not reserve its nonoverlapping bits.
      adapter third(mux, 0b0000'0100);
      expect(that % true == i2c.calls.empty());
    }
    adapter all(mux, 0xFF);
    expect(that % true == i2c.calls.empty());
  };

  "adapter destruction releases only its own ports"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c, lock);
    adapter first(mux, 0x01);

    // Exercise
    {
      adapter second(mux, 0x02);
    }
    adapter second(mux, 0x02);

    // Verify
    expect(throws<hal::device_or_resource_busy>(
      [&] { adapter overlap(mux, 0x01); }));
  };

  "different muxes have independent port reservations"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type first_mux(i2c, lock, 0x70);
    mux_type second_mux(i2c, lock, 0x71);

    // Exercise
    adapter first(first_mux, 0xFF);
    adapter second(second_mux, 0xFF);

    // Verify
    expect(that % true == i2c.calls.empty());
  };

  "adapter selects its full mask and forwards a combined transaction"_test =
    [] {
      // Setup
      test::fake_i2c i2c;
      mux_type mux(i2c, lock, 0x73);
      adapter bus(mux, 0b1000'0100);
      std::array<hal::byte, 2> const out{ 0x12, 0x34 };
      std::array<hal::byte, 2> in{};
      i2c.read_queue = { 0x56, 0x78 };

      // Exercise
      hal::i2c& device_bus = bus;
      device_bus.transaction(0x40, { out }, { in });

      // Verify
      expect(fatal(that % 2U == i2c.calls.size()));
      expect(that % 0x73 == i2c.calls[0].address);
      expect(that % std::vector<hal::byte>{ 0b1000'0100 } ==
             i2c.calls[0].written);
      expect(that % 0U == i2c.calls[0].read_size);
      expect(that % 0x40 == i2c.calls[1].address);
      expect(that % std::vector<hal::byte>{ 0x12, 0x34 } ==
             i2c.calls[1].written);
      expect(that % 2U == i2c.calls[1].read_size);
      expect(that % std::array<hal::byte, 2>{ 0x56, 0x78 } == in);
    };

  "adapter selects its ports before every transaction"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c, lock);
    adapter first(mux, 0x01);
    adapter second(mux, 0x02);

    // Exercise
    first.transaction(0x40, {}, {});
    first.transaction(0x41, {}, {});
    second.transaction(0x40, {}, {});
    first.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 8U == i2c.calls.size()));
    for (std::size_t select = 0; select < i2c.calls.size(); select += 2) {
      expect(that % mux_type::default_address == i2c.calls[select].address);
    }
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[0].written);
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[2].written);
    expect(that % 0x41 == i2c.calls[3].address);
    expect(that % std::vector<hal::byte>{ 0x02 } == i2c.calls[4].written);
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[6].written);
  };

  "adapter selects its ports even after ports() selected them"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c, lock);
    adapter bus(mux, 0x01);

    // Exercise
    mux.ports(0x01);
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 3U == i2c.calls.size()));
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[1].written);
    expect(that % 0x40 == i2c.calls[2].address);
  };

  "failed selection stops forwarding"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c, lock);
    adapter bus(mux, 0x01);
    i2c.missing_address = mux_type::default_address;

    // Exercise
    expect(throws<hal::no_such_device>([&] { bus.transaction(0x40, {}, {}); }));
    expect(that % 1U == i2c.calls.size());
    i2c.missing_address.reset();
    bus.transaction(0x40, {}, {});

    // Verify
    expect(fatal(that % 3U == i2c.calls.size()));
    expect(that % std::vector<hal::byte>{ 0x01 } == i2c.calls[1].written);
    expect(that % 0x40 == i2c.calls[2].address);
  };

  "downstream errors propagate and are not retried"_test = [] {
    // Setup
    test::fake_i2c i2c;
    mux_type mux(i2c, lock);
    adapter bus(mux, 0x01);
    i2c.missing_address = 0x40;

    // Exercise
    expect(throws<hal::no_such_device>([&] { bus.transaction(0x40, {}, {}); }));

    // Verify
    expect(that % 2U == i2c.calls.size());
  };
}

void lock_test()
{
  using namespace boost::ut;
  using mux_type = hal::expander::tca9548a;
  using adapter = mux_type::i2c;

  "adapter holds the lock across the selection and the transaction"_test = [] {
    // Setup
    test::fake_i2c i2c;
    recording_lock mux_lock(i2c);
    mux_type mux(i2c, mux_lock);
    adapter bus(mux, 0x01);
    mux_lock.events.clear();

    // Exercise
    bus.transaction(0x40, {}, {});

    // Verify
    expect(that % std::vector<std::string>{ "lock@0", "unlock@2" } ==
           mux_lock.events);
  };

  "adapter releases the lock when the transaction throws"_test = [] {
    // Setup
    test::fake_i2c i2c;
    recording_lock mux_lock(i2c);
    mux_type mux(i2c, mux_lock);
    adapter bus(mux, 0x01);
    mux_lock.events.clear();
    i2c.missing_address = 0x40;

    // Exercise
    expect(throws<hal::no_such_device>([&] { bus.transaction(0x40, {}, {}); }));

    // Verify
    expect(that % std::vector<std::string>{ "lock@0", "unlock@2" } ==
           mux_lock.events);
  };

  "ports() holds the lock"_test = [] {
    // Setup
    test::fake_i2c i2c;
    recording_lock mux_lock(i2c);
    mux_type mux(i2c, mux_lock);

    // Exercise
    mux.ports(0x01);
    static_cast<void>(mux.ports());

    // Verify
    expect(that %
             std::vector<std::string>{
               "lock@0", "unlock@1", "lock@1", "unlock@2" } ==
           mux_lock.events);
  };

  "adapter construction and destruction hold the lock"_test = [] {
    // Setup
    test::fake_i2c i2c;
    recording_lock mux_lock(i2c);
    mux_type mux(i2c, mux_lock);

    // Exercise
    {
      adapter bus(mux, 0x01);
    }

    // Verify
    expect(that %
             std::vector<std::string>{
               "lock@0", "unlock@0", "lock@0", "unlock@0" } ==
           mux_lock.events);
  };
}
}  // namespace

int main()
{
  constructor_test();
  set_ports_test();
  get_ports_status_test();
  i2c_adapter_test();
  lock_test();
}
