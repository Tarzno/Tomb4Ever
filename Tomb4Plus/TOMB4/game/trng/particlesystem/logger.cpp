// Tomb4Plus port of Plugin_ParticleSystem (log 790).
//
// The plugin's logger writes to a Windows console or to a dated text file,
// when the script asks for one (Plugin= ..., MPS_LOGGER_CONSOLE / _FILE).
// Here every message goes to the engine's log (stderr -> /tmp/hm.log), with
// the plugin's own level tags: an ERROR is what halts a script in the
// original too, so it is logged at the engine's lowest verbosity; INFO and
// DEBUG (a script's print()) need T4P_LOG_LEVEL >= 5 or T4P_DEBUG_PARTICLES.
#include "pch.h"
#include "logger.h"
#include "../../../tomb4/pch.h"
#include "../../../specific/function_stubs.h"

namespace
{
	LoggerType currentType;
	LogLevel currentLevel;

	void Emit(LogLevel level, const char* tag, const char* string)
	{
		if (level < currentLevel)
			return;
		if (level >= LOG_WARN || T4P_GETENV("T4P_DEBUG_PARTICLES"))
		{
			fprintf(stderr, "ParticleSystem %s%s\n", tag, string ? string : "(null)");
			fflush(stderr);
		}
		else
			Log(5, "ParticleSystem %s%s", tag, string ? string : "(null)");
	}
}

LoggerType Logger::GetCurrentType()
{
	return currentType;
}

LogLevel Logger::GetCurrentLevel()
{
	return currentLevel;
}

void Logger::SetLogLevel(LogLevel logLevel)
{
	currentLevel = logLevel;
}

void Logger::Create(LoggerType type)
{
	currentType = type;
}

void Logger::Information(const char* string)
{
	Emit(LOG_INFO, "INFO: ", string);
}

void Logger::Debug(const char* string)
{
	Emit(LOG_DEBUG, "DEBUG: ", string);
}

void Logger::Warning(const char* string)
{
	Emit(LOG_WARN, "WARN: ", string);
}

void Logger::Error(const char* string)
{
	Emit(LOG_ERROR, "ERROR: ", string);
}

void Logger::Close()
{
	currentType = LOGGER_NONE;
}
