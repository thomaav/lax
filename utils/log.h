#pragma once

class loggerp
{
public:
	virtual ~loggerp() = default;
	virtual void log(const char *str) = 0;
};

class logger
{
public:
	static void register_logger(loggerp *logger);

	static void info(const char *format, ...);
	static void warn(const char *format, ...);
	static void error(const char *format, ...);

private:
	static loggerp *m_logger;
};
