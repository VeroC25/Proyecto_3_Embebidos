#include <unity.h>

#include "medsafe_state_machine.h"

using namespace MedSafe;

static StateConfig config;

void setUp() {
    config.lightCloseThresholdPct = 70.0F;
    config.lightReleaseThresholdPct = 55.0F;
    config.temperatureAlarmC = 30.0F;
    config.lightConfirmationMs = 5000;
    config.preCloseWarningMs = 2000;
    config.movementTimeoutMs = 3000;
}

void tearDown() {}

void test_initial_closed_switch() {
    LidStateMachine machine(config);
    machine.begin(false, true, 0);
    TEST_ASSERT_EQUAL(LidState::CLOSED, machine.state());
}

void test_open_command_requires_closed_confirmation() {
    LidStateMachine machine(config);
    machine.begin(false, true, 0);
    ControlCommand command;
    command.action = CommandAction::OPEN;
    TEST_ASSERT_TRUE(machine.handleCommand(command, 100));
    TEST_ASSERT_EQUAL(LidState::OPENING, machine.state());

    SensorSample sample;
    sample.lightInsideValid = true;
    machine.update(sample, true, false, 500);
    TEST_ASSERT_EQUAL(LidState::OPEN, machine.state());
}

void test_close_rpc_requires_open_state_and_closed_switch() {
    LidStateMachine machine(config);
    ControlCommand command;
    command.origin = CommandOrigin::RPC;
    command.action = CommandAction::CLOSE;
    machine.begin(false, true, 0);
    TEST_ASSERT_FALSE(machine.handleCommand(command, 100));
    TEST_ASSERT_EQUAL(LidState::CLOSED, machine.state());

    machine.begin(true, false, 200);
    TEST_ASSERT_TRUE(machine.handleCommand(command, 300));
    TEST_ASSERT_EQUAL(LidState::CLOSING, machine.state());

    SensorSample sample;
    sample.lightInsideValid = true;
    machine.update(sample, false, false, 400);
    TEST_ASSERT_EQUAL(LidState::CLOSING, machine.state());
    machine.update(sample, false, true, 500);
    TEST_ASSERT_EQUAL(LidState::CLOSED, machine.state());
}

void test_light_confirmation_and_warning_hysteresis() {
    LidStateMachine machine(config);
    machine.begin(true, false, 0);

    SensorSample sample;
    sample.lightInsideValid = true;
    sample.lightInsidePct = 75.0F;
    machine.update(sample, true, false, 100);
    machine.update(sample, true, false, 5100);
    TEST_ASSERT_EQUAL(LidState::WARNING, machine.state());

    sample.lightInsidePct = 50.0F;
    machine.update(sample, true, false, 5200);
    TEST_ASSERT_EQUAL(LidState::OPEN, machine.state());
}

void test_movement_timeout_enters_fault() {
    LidStateMachine machine(config);
    machine.begin(false, true, 0);
    ControlCommand command;
    command.action = CommandAction::OPEN;
    TEST_ASSERT_TRUE(machine.handleCommand(command, 100));

    SensorSample sample;
    sample.lightInsideValid = true;
    machine.update(sample, false, false, 3101);
    TEST_ASSERT_EQUAL(LidState::FAULT, machine.state());
}

void test_both_switches_is_fault() {
    LidStateMachine machine(config);
    SensorSample sample;
    sample.lightInsideValid = true;
    machine.begin(true, true, 0);
    machine.update(sample, true, true, 100);
    TEST_ASSERT_EQUAL(LidState::FAULT, machine.state());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_initial_closed_switch);
    RUN_TEST(test_open_command_requires_closed_confirmation);
    RUN_TEST(test_close_rpc_requires_open_state_and_closed_switch);
    RUN_TEST(test_light_confirmation_and_warning_hysteresis);
    RUN_TEST(test_movement_timeout_enters_fault);
    RUN_TEST(test_both_switches_is_fault);
    return UNITY_END();
}
