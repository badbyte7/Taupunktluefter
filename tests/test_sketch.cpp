// Unit tests of the sketch. Run them with tests/run.py.
//
// Every test runs in its own process, so it starts with fresh static variables
// like after a reboot of the device.
#include "Arduino.h"
#include "sketch.inc"

#include <csetjmp>
#include <csignal>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

struct Test { const char *name; void (*run)(); };
static std::vector<Test> tests;

#define TEST(name) \
	static void name(); \
	static bool name##_added = (tests.push_back({#name, name}), true); \
	static void name()

#define STR_(x) #x
#define STR(x) STR_(x)
#define CHECK(cond) \
	do { if (!(cond)) fail("line " STR(__LINE__) ": " #cond); } while (0)
#define CHECK_NEAR(value, expected, tolerance) \
	do { double v_ = (value); if (!(fabs(v_ - (expected)) <= (tolerance))) \
		fail("line " STR(__LINE__) ": " #value " = " + std::to_string(v_)); } while (0)

// Runs code, which has to end in the endless loop waiting for the watchdog.
static sigjmp_buf rebootJump;
static void onEndlessLoop(int) { siglongjmp(rebootJump, 1); }
template <class T> static bool reboots(T code_)
{
	signal(SIGALRM, onEndlessLoop);
	if (sigsetjmp(rebootJump, 1))
		return true;
	itimerval t = {{0, 0}, {0, 300000}};
	setitimer(ITIMER_REAL, &t, nullptr);
	code_();
	t = {};
	setitimer(ITIMER_REAL, &t, nullptr);
	return false;
}

static const uint32_t MINUTE = 60000;

static size_t count(const std::string &text_, const std::string &part_)
{
	size_t cnt = 0;
	for (size_t p = 0; (p = text_.find(part_, p)) != std::string::npos; p += part_.size())
		cnt++;
	return cnt;
}

// Sets the real values, the fake sensors then return the matching raw values.
static void setAir(float tI_, float hI_, float tO_, float hO_)
{
	dhtI.temperature = tI_ - CORRECTION_T_I;
	dhtI.humidity = hI_ - CORRECTION_H_I;
	dhtA.temperature = tO_ - CORRECTION_T_O;
	dhtA.humidity = fmin(hO_ - CORRECTION_H_O, 99.9);
}

static bool isFanPinOn() { return pins[FAN_PIN] == FAN_ON; }

static void runLoopFor(uint32_t ms_)
{
	uint32_t start = fakeMillis;
	while (fakeMillis - start < ms_)
		loop();
}

// Keeps the state between the calls, like loop() does.
struct Fan
{
	bool isOn = false, hasChanged = false, isOnHold = false;
	uint32_t seconds = 0;

	void update(float deltaDP_, float tI_ = 15, float tO_ = 5)
	{
		MeasurePoint mp = {tI_, tO_, 50, 50, deltaDP_, 0};
		hasChanged = false;
		calculateFanState(mp, &isOn, &hasChanged, &isOnHold, &seconds);
	}
};


//// Sensor values

TEST(humidity_outside_uses_offset)
{
	CHECK_NEAR(correctHumidityO(66), 66 + CORRECTION_H_O, 0.01);
	CHECK_NEAR(correctHumidityO(99.4), 99.4 + CORRECTION_H_O, 0.01);
}

TEST(humidity_outside_is_100_if_saturated)
{
	CHECK(correctHumidityO(99.5) == 100);
	CHECK(correctHumidityO(99.9) == 100);
}

TEST(humidity_outside_keeps_read_error)
{
	CHECK(isnan(correctHumidityO(NAN)));
}

TEST(dew_point)
{
	CHECK_NEAR(calcDewPoint(20, 50), 9.3, 0.1);
	CHECK_NEAR(calcDewPoint(10, 81), 6.9, 0.1);
	CHECK_NEAR(calcDewPoint(10, 100), 10, 0.01);
	CHECK_NEAR(calcDewPoint(-5, 100), -5, 0.01);
}

TEST(sensor_limits)
{
	MeasurePoint ok = {15, 5, 60, 100, 0, 0};
	CHECK(checkSensorValuesI(ok) == "" && checkSensorValuesO(ok) == "");

	MeasurePoint mp = {81, -41, 101, 0, 0, 0};
	CHECK(checkSensorValuesI(mp) == "hI>100 tI>80 ");
	CHECK(checkSensorValuesO(mp) == "hO<1 tO<-40 ");

	mp = {-41, 81, 0, 101, 0, 0};
	CHECK(checkSensorValuesI(mp) == "hI<1 tI<-40 ");
	CHECK(checkSensorValuesO(mp) == "hO>100 tO>80 ");

	mp = {15, NAN, NAN, 50, 0, 0};
	CHECK(checkSensorValuesI(mp) == "hI=NAN ");
	CHECK(checkSensorValuesO(mp) == "tO=NAN ");

	mp = {NAN, 5, 60, NAN, 0, 0};
	CHECK(checkSensorValuesI(mp) == "tI=NAN ");
	CHECK(checkSensorValuesO(mp) == "hO=NAN ");
}

TEST(failed_read_is_repeated)
{
	setAir(15, 60, 5, 50);
	dhtA.humidityQueue = {NAN, NAN};
	MeasurePoint mp;
	CHECK(!reboots([&] { mp = makeMeasurement(); }));
	CHECK_NEAR(mp.humidityO, 50, 0.01);
	CHECK(fakeMillis >= 2 * 2000); // The DHT22 needs 2s between two reads.
}

TEST(permanent_sensor_error_reboots_with_fan_off)
{
	dhtI.humidity = NAN;
	pins[FAN_PIN] = FAN_ON;
	CHECK(reboots([] { makeMeasurement(); }));
	CHECK(!isFanPinOn());
	CHECK(count(sdContent, "Sensor error: hI=NAN") == 1);
	CHECK(count(lcd.lines[0], "Sensor error:") == 1);
	CHECK(count(lcd.lines[1], "hI=NAN") == 1);
}

TEST(sensor_error_at_start_reboots_with_fan_off)
{
	dhtA.temperature = NAN;
	pins[FAN_PIN] = FAN_ON;
	CHECK(reboots([] { checkSensors(); }));
	CHECK(!isFanPinOn());
	CHECK(count(sdContent, "reboot error") == 1);
	CHECK(count(lcd.lines[0], "Reboot due to error") == 1);
}

TEST(average_ignores_unused_entries)
{
	MeasurePoint mps[3] = {
		{10, 0, 50, 60, 4, -2},
		{20, 2, 70, 80, 6, -4},
		{1000, 1000, 1000, 1000, 1000, 1000},
	};
	MeasurePoint avg = calculateAverage(mps, 3);
	CHECK_NEAR(avg.temperatureI, 15, 0.01);
	CHECK_NEAR(avg.temperatureO, 1, 0.01);
	CHECK_NEAR(avg.humidityI, 60, 0.01);
	CHECK_NEAR(avg.humidityO, 70, 0.01);
	CHECK_NEAR(avg.dewPointI, 5, 0.01);
	CHECK_NEAR(avg.dewPointO, -3, 0.01);
}


//// Fan control

TEST(fan_dew_point_limits)
{
	const float off = SWITCH_OFF_LIMIT, on = SWITCH_OFF_LIMIT + HYSTERESE;
	CHECK(calculateFanState(15, 5, on + 0.1, false));
	CHECK(!calculateFanState(15, 5, off - 0.1, true));
	// Keep the state in between.
	CHECK(!calculateFanState(15, 5, on - 0.1, false));
	CHECK(calculateFanState(15, 5, off + 0.1, true));
}

TEST(fan_minimum_temperature_inside)
{
	CHECK(calculateFanState(TEMP_I_MIN, 5, 9, true));
	CHECK(!calculateFanState(TEMP_I_MIN - 0.1, 5, 9, true));
	CHECK(!calculateFanState(TEMP_I_MIN + TEMP_HYSTERESE - 0.1, 5, 9, false));
	CHECK(calculateFanState(TEMP_I_MIN + TEMP_HYSTERESE, 5, 9, false));
}

TEST(fan_minimum_temperature_outside)
{
	CHECK(calculateFanState(15, TEMP_O_MIN, 9, true));
	CHECK(!calculateFanState(15, TEMP_O_MIN - 0.1, 9, true));
	CHECK(!calculateFanState(15, TEMP_O_MIN + TEMP_HYSTERESE - 0.1, 9, false));
	CHECK(calculateFanState(15, TEMP_O_MIN + TEMP_HYSTERESE, 9, false));
}

TEST(fan_hold_time)
{
	Fan fan;
	fan.update(9);
	CHECK(fan.isOn && fan.hasChanged); // The first change is allowed immediately.

	fakeMillis += MIN_STATE_CHANGE_INTERVAL_MINUTES * MINUTE - 1000;
	fan.update(0);
	CHECK(fan.isOn && fan.isOnHold && !fan.hasChanged);

	fakeMillis += 1000;
	fan.update(0);
	CHECK(!fan.isOn && !fan.isOnHold && fan.hasChanged);
}

TEST(fan_state_time_does_not_overflow)
{
	Fan fan;
	fan.update(9);
	for (int i = 0; i < 24 * 60; i++)
	{
		fakeMillis += MINUTE;
		fan.update(9);
	}
	CHECK(fan.seconds == 24 * 3600UL);
}

TEST(fan_hold_time_with_millis_overflow)
{
	Fan fan;
	fakeMillis = UINT32_MAX - 2 * MINUTE;
	fan.update(9);
	CHECK(fan.isOn);
	fakeMillis += 5 * MINUTE;
	fan.update(0);
	CHECK(fan.isOn && fan.isOnHold);
	fakeMillis += 5 * MINUTE + 1000;
	fan.update(0);
	CHECK(!fan.isOn);
}


//// Logging

static const MeasurePoint LOG_MP = {23.4, -10.5, 55.5, 100, 13.9, -10.5};

static void logAt(int day_, int hour_, int minute_, bool isFanOn_, bool hasChanged_)
{
	Ds1302::now.day = day_;
	Ds1302::now.hour = hour_;
	Ds1302::now.minute = minute_;
	getNow();
	logValuesToSD(LOG_MP, isFanOn_, hasChanged_);
}

TEST(log_line)
{
	logAt(1, 12, 0, true, true);
	CHECK(count(sdContent, "Date/Time;") == 1);
	CHECK(count(sdContent, "\n2027-01-01 12:00:00;23.4;55.5;13.9;-10.5;100.0;-10.5;1;0;0;\n") == 1);
}

TEST(log_fan_time_over_midnight)
{
	logAt(1, 12, 0, false, false);
	logAt(1, 23, 0, true, true);
	sdContent = "x";
	logAt(2, 0, 0, true, false);
	CHECK(count(sdContent, ";1;60;0;\n") == 1);
	logAt(2, 1, 30, false, true);
	sdContent = "x";
	logAt(3, 0, 0, false, false);
	CHECK(count(sdContent, ";0;90;0;\n") == 1);
}

TEST(log_interval_with_millis_overflow)
{
	fakeMillis = UINT32_MAX - 15 * MINUTE;
	wdt_reset();
	logAt(1, 12, 0, false, false); // Starts the interval.
	sdContent = "x";
	for (int i = 0; i < 60; i++)
	{
		fakeMillis += MINUTE;
		wdt_reset();
		logAt(1, 12, 0, false, false);
	}
	CHECK(count(sdContent, "\n") >= 5 && count(sdContent, "\n") <= 6);
}


//// Complete program

TEST(program_ventilates_with_dry_air_outside)
{
	setAir(15, 70, 5, 60);
	setup();
	loop();
	CHECK(isFanPinOn());
	loop(); // The first loop ends with the messages of the logging.
	CHECK(count(lcd.lines[0], "Fan ON") == 1);

	// It gets humid outside.
	setAir(15, 70, 15, 80);
	runLoopFor(20 * MINUTE);
	CHECK(!isFanPinOn());
}

TEST(program_stays_off_in_fog)
{
	// Dew points are 12.3°C inside and 12°C outside. With the offset only, the
	// fan would see 9.4°C outside. That is not enough to turn on, but to stay on.
	setAir(15, 70, 2, 60);
	setup();
	loop();
	CHECK(isFanPinOn());

	setAir(15, 84, 12, 100);
	runLoopFor(20 * MINUTE);
	CHECK(!isFanPinOn());
}

TEST(program_runs_without_sd_card)
{
	isSdInserted = false;
	setAir(15, 70, 5, 60);
	setup();
	runLoopFor(30 * MINUTE);
	CHECK(isFanPinOn());
	CHECK(sdContent.empty());
}

TEST(program_keeps_display_and_watchdog_ok_in_frost)
{
	setAir(-12.5, 88, -25.5, 100);
	setup();
	runLoopFor(30 * MINUTE);
	CHECK(!isFanPinOn());
}


int main()
{
	int failed = 0;
	for (const Test &test : tests)
	{
		fflush(stdout);
		pid_t pid = fork();
		if (pid == 0)
		{
			alarm(10);
			test.run();
			fflush(stdout);
			_Exit(0);
		}
		int status = 0;
		waitpid(pid, &status, 0);
		bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
		if (WIFSIGNALED(status))
			printf("    killed by signal %d\n", WTERMSIG(status));
		printf("%s  %s\n", ok ? "ok    " : "FAILED", test.name);
		failed += !ok;
	}
	printf("\n%zu tests, %d failed\n", tests.size(), failed);
	return failed != 0;
}
