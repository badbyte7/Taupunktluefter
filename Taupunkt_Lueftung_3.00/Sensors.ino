void checkSensors()
{
	MeasurePoint mp = readSensorValues();

	lcd.clear();
	lcd.setCursor(2, 0);
	lcd.print(F("Sensor test"));

	handleErrorResult(
		checkSensorValuesI(mp),
		F("Sensor I"),
		1
	);
	handleErrorResult(
		checkSensorValuesO(mp),
		F("Sensor O"),
		2
	);

	// Display time
	delay(3000);
	wdt_reset();
}

static void handleErrorResult(
	const String &error_,
	const String &sensorName_,
	int lineNumber_
)
{
	if (error_.length() == 0)
	{
		lcd.setCursor(0, lineNumber_);
		lcd.print(sensorName_);
		lcd.print(F(": OK"));

		#if IS_USB_DEBUG_ENABLED
			Serial.print(sensorName_);
			Serial.println(F(": OK"));
		#endif
		return;
	}

	// Turn fan off.
	digitalWrite(FAN_PIN, FAN_OFF);

	lcd.setCursor(0, lineNumber_);
	lcd.print(sensorName_);
	lcd.print(F(": ERROR"));

	#if IS_USB_DEBUG_ENABLED
		Serial.print(sensorName_);
		Serial.println(F(": ERROR"));
	#endif

	lcd.setCursor(0, 3); // Last line
	lcd.print(error_);

	// Display time
	delay(3000);
	wdt_reset();

	// Log first, because this overwrites the display.
	writeMsgToSD(String(F(";;;;;;;;;reboot error;")));

	lcd.clear();
	lcd.setCursor(0, 0);
	lcd.print(F("Reboot due to error"));

	// Wait for watchdog.
	while (1)
		;
}

MeasurePoint makeMeasurement()
{
	MeasurePoint mp = readSensorValues();

	String error = checkSensorValuesI(mp);
	if (error.length() == 0)
	{
		error = checkSensorValuesO(mp);
	}

	if (error.length() == 0)
	{
		wdt_reset();

		// Calculate dew point.
		mp.dewPointI = calcDewPoint(mp.temperatureI, mp.humidityI);
		mp.dewPointO = calcDewPoint(mp.temperatureO, mp.humidityO);

		return mp;
	}

	// Turn fan off.
	digitalWrite(FAN_PIN, FAN_OFF);

	// Log first, because this overwrites the display.
	String msg(F(";;;;;;;;;Sensor error: "));
	msg.concat(error);
	msg.concat(F(";"));
	writeMsgToSD(msg);

	lcd.clear();
	lcd.setCursor(0, 0);
	lcd.print(F("Sensor error: "));
	lcd.setCursor(0, 1);
	lcd.print(error);

	// Display time
	delay(3000);
	wdt_reset();

	// Wait for Watchdog.
	while(1)
		;
}

#if IS_SENSOR_RESET_ENABLED
// Reset both sensors by cutting their power.
static void resetSensors()
{
	digitalWrite(DHT_POWER_PIN, LOW);

	// Pull the data pins low too, otherwise they would still power the sensors.
	// Write first, to not drive the pins high when switching to output.
	digitalWrite(DHT_PIN_I, LOW);
	digitalWrite(DHT_PIN_O, LOW);
	pinMode(DHT_PIN_I, OUTPUT);
	pinMode(DHT_PIN_O, OUTPUT);

	delay(1000);

	digitalWrite(DHT_POWER_PIN, HIGH);

	// Sets the data pins to input again.
	dhtI.begin();
	dhtA.begin();
}
#endif

// The sensor can't show more than 99.9%. With the negative correction, humid air
// would look too dry then. The real value is unknown, so assume the worst case.
static float correctHumidityO(float raw_)
{
	if (raw_ >= SATURATION_H_O)
		return 100.0;

	return raw_ + CORRECTION_H_O;
}

static MeasurePoint readSensorValues()
{
	MeasurePoint mp {};

	for (uint8_t i = 0; i < SENSOR_READ_ATTEMPTS; i++)
	{
		// The DHT22 needs 2s between two reads. Until then, the library
		// returns the values of the last read.
		if (i > 0)
		{
			#if IS_SENSOR_RESET_ENABLED
				resetSensors();
			#endif
			delay(2100);
		}

		wdt_reset();

		// Read sensor values.
		mp.humidityI = dhtI.readHumidity() + CORRECTION_H_I;
		mp.temperatureI = dhtI.readTemperature() + CORRECTION_T_I;
		mp.humidityO = correctHumidityO(dhtA.readHumidity());
		mp.temperatureO = dhtA.readTemperature() + CORRECTION_T_O;

		if (checkSensorValuesI(mp).length() == 0 && checkSensorValuesO(mp).length() == 0)
			break;
	}

	return mp;
}

static String checkSensorValuesI(const MeasurePoint &mp_)
{
	String error;

	if (isnan(mp_.humidityI))
	{
		error += F("hI=NAN ");
	}
	else if(isnan(mp_.temperatureI))
	{
		error += F("tI=NAN ");
	}
	else
	{
		if (mp_.humidityI > 100)
			error += F("hI>100 ");
		if (mp_.humidityI < 1)
			error += F("hI<1 ");
		if (mp_.temperatureI < -40)
			error += F("tI<-40 ");
		if (mp_.temperatureI > 80)
			error += F("tI>80 ");
	}

	return error;
}

static String checkSensorValuesO(const MeasurePoint &mp_)
{
	String error;

	if (isnan(mp_.humidityO))
	{
		error += F("hO=NAN ");
	}
	else if (isnan(mp_.temperatureO))
	{
		error += F("tO=NAN ");
	}
	else
	{
		if (mp_.humidityO > 100)
			error += F("hO>100 ");
		if (mp_.humidityO < 1)
			error += F("hO<1 ");
		if (mp_.temperatureO < -40)
			error += F("tO<-40 ");
		if (mp_.temperatureO  > 80)
			error += F("tO>80 ");
	}

	return error;
}

static float calcDewPoint(float t, float h)
{
	float a = 0.0;
	float b = 0.0;

	if (t >= 0)
	{
		a = 7.5;
		b = 237.3;
	}
	else if (t < 0)
	{
		a = 7.6;
		b = 240.7;
	}

	// Sättigungsdampfdruck in hPa
	float sdd = 6.1078 * pow(10, (a * t) / (b + t));

	// Steam preassure in hPa
	float dd = sdd * (h / 100);

	// v-parameter
	float v = log10(dd / 6.1078);

	// Dew point temperature (°C)
	return (b * v) / (a - v);
}
