// Fakes of everything the sketch uses from Arduino and its libraries.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>

using std::isnan;

[[noreturn]] inline void fail(const std::string &msg_)
{
	printf("    %s\n", msg_.c_str());
	fflush(stdout);
	_Exit(1);
}

typedef uint8_t byte;
#define F(x) x
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define B00000 0
#define B00100 4
#define B00101 5
#define B00111 7

struct String : std::string
{
	using std::string::string;
	String() {}
	String(const std::string &s_) : std::string(s_) {}
	void concat(const std::string &s_) { append(s_); }
};

// Time and watchdog
inline uint32_t fakeMillis = 0;
inline uint32_t lastWatchdogReset = 0;
#define WDTO_8S 9

inline uint32_t millis() { return fakeMillis; }
inline void wdt_reset() { lastWatchdogReset = fakeMillis; }
inline void wdt_enable(int) { wdt_reset(); }
inline void delay(uint32_t ms_)
{
	fakeMillis += ms_;
	if (fakeMillis - lastWatchdogReset >= 8000)
		fail("watchdog would reboot the device");
}

// Pins
inline std::map<int, int> pins;
inline void pinMode(int, int) {}
inline void digitalWrite(int pin_, int value_) { pins[pin_] = value_; }

inline char *dtostrf(double value_, int width_, int precision_, char *buf_)
{
	sprintf(buf_, "%*.*f", width_, precision_, value_);
	return buf_;
}

// Display, fails if something is written outside of it.
struct LiquidCrystal_I2C
{
	int cols, rows, col = 0, row = 0;
	std::string lines[4];

	LiquidCrystal_I2C(int, int cols_, int rows_) : cols(cols_), rows(rows_) { clear(); }
	void init() {}
	void backlight() {}
	void createChar(int, byte *) {}
	void clear()
	{
		for (auto &l : lines)
			l = std::string(cols, ' ');
		col = row = 0;
	}
	void setCursor(int col_, int row_)
	{
		if (col_ >= cols || row_ >= rows)
			fail("LCD: cursor outside of the display");
		col = col_;
		row = row_;
	}
	void write(uint8_t c_)
	{
		if (c_ == '\r' || c_ == '\n')
			fail("LCD: line break is shown as garbage");
		if (col >= cols)
			fail("LCD: line too long: " + lines[row]);
		lines[row][col++] = c_ == 0 ? '*' : c_ == 1 ? '|' : c_;
	}
	void print(const std::string &s_) { for (char c : s_) write(c); }
	void print(double value_, int precision_ = 2)
	{
		char buf[32];
		snprintf(buf, sizeof buf, "%.*f", precision_, value_);
		print(std::string(buf));
	}
	template <class T> void println(const T &v_) { print(v_); write('\r'); write('\n'); }
};

// Sensors. Returns the queued values first, then always the fixed value.
#define DHT22 22
struct DHT
{
	float humidity = 50, temperature = 20;
	std::deque<float> humidityQueue;

	DHT(int, int) {}
	void begin() {}
	float readTemperature() { return temperature; }
	float readHumidity()
	{
		if (humidityQueue.empty())
			return humidity;
		float h = humidityQueue.front();
		humidityQueue.pop_front();
		return h;
	}
};

// Clock
struct Ds1302
{
	struct DateTime { uint8_t year, month, day, hour, minute, second, dow; };
	inline static DateTime now = {27, 1, 1, 12, 0, 0, 5};

	Ds1302(int, int, int) {}
	void init() {}
	void getDateTime(DateTime *dt_) { *dt_ = now; }
	void setDateTime(DateTime *dt_) { now = *dt_; }
};

// SD card with a single file
#define FILE_WRITE 1
inline bool isSdInserted = true;
inline std::string sdContent;
struct File
{
	void print(const std::string &s_) { sdContent += s_; }
	void println(const std::string &s_) { sdContent += s_ + "\n"; }
	void close() {}
};
struct SDClass
{
	bool begin(int) { return isSdInserted; }
	bool exists(const char *) { return !sdContent.empty(); }
	File open(const char *, int) { return File(); }
};
inline SDClass SD;
