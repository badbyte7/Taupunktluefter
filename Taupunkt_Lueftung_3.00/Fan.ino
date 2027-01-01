float calculateFanState(
	const MeasurePoint &measurePoint_,
	bool *isFanOn_,
	bool *hasStateChanged_,
	bool *isStateOnHold_,
	unsigned long *stateTimeSeconds_
)
{
	float deltaDP = measurePoint_.dewPointI - measurePoint_.dewPointO;

	// Use millis() instead of the RTC, so the hold time also elapses, if the
	// clock has stopped or is not available.
	static unsigned long lastMillis = 0;
	static bool hasEverChanged = false;

	unsigned long elapsedSeconds = (millis() - lastMillis) / 1000;
	lastMillis += elapsedSeconds * 1000;
	*stateTimeSeconds_ += elapsedSeconds;

	#if IS_USB_DEBUG_ENABLED
		Serial.print(F("stateTimeSeconds: "));
		Serial.println(*stateTimeSeconds_);
	#endif

	// The first change after a start is allowed immediately.
	*isStateOnHold_ = false;
	if (hasEverChanged && *stateTimeSeconds_ < MIN_STATE_CHANGE_INTERVAL_MINUTES * 60)
	{
		*isStateOnHold_ = true;
		return deltaDP;
	}

	#if IS_USB_DEBUG_ENABLED
		Serial.println(F("onHold = false"));
	#endif

	bool shouldFanBeOn = calculateFanState(
		measurePoint_.temperatureI,
		measurePoint_.temperatureO,
		deltaDP,
		*isFanOn_
	);

	if (shouldFanBeOn == *isFanOn_)
	{
		return deltaDP;
	}

	#if IS_USB_DEBUG_ENABLED
		Serial.print(F("state change "));
		Serial.print(*isFanOn_);
		Serial.print(F(" -> "));
		Serial.println(shouldFanBeOn);
	#endif

	*isFanOn_ = shouldFanBeOn;
	*hasStateChanged_ = true;

	*stateTimeSeconds_ = 0;
	hasEverChanged = true;

	return deltaDP;
}

static bool calculateFanState(float tI_, float tO_, float deltaDP_, bool isFanOn_)
{
	// If the fan is off, it has to be a bit warmer to turn it on again.
	float tempHysteresis = isFanOn_ ? 0.0 : TEMP_HYSTERESE;

	if (tI_ < TEMP_I_MIN + tempHysteresis)
		return false;
	if (tO_ < TEMP_O_MIN + tempHysteresis)
		return false;
	if (SWITCH_OFF_LIMIT + HYSTERESE < deltaDP_)
		return true;
	if (deltaDP_ < SWITCH_OFF_LIMIT)
		return false;

	// Within the hysteresis: Keep current state.
	return isFanOn_;
}
