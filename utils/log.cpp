#include <cstdarg>
#include <cstdio>
#include <string>

#include "log.h"

loggerp *logger::m_logger = nullptr;

static void log_message(loggerp *logger, const char *prefix, const char *format, va_list args)
{
	const std::string prefixed_format = std::string(prefix) + format;
	char buffer[1024];
	vsnprintf(buffer, sizeof(buffer), prefixed_format.c_str(), args);

	if (nullptr != logger)
	{
		logger->log(buffer);
	}
	else
	{
		printf("%s\n", buffer);
	}
}

void logger::register_logger(loggerp *logger)
{
	m_logger = logger;
}

void logger::info(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	log_message(m_logger, "[INFO]: ", format, args);
	va_end(args);
}

void logger::warn(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	log_message(m_logger, "[WARNING]: ", format, args);
	va_end(args);
}

void logger::error(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	log_message(m_logger, "[ERROR]: ", format, args);
	va_end(args);
}
