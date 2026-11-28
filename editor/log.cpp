#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>

#include "log.h"

void console_logger::log(const char *str)
{
	time_t t = time(nullptr);
	tm tm = {};
#ifdef _WIN32
	localtime_s(&tm, &t);
#else
	localtime_r(&t, &tm);
#endif
	std::ostringstream oss;
	oss << std::put_time(&tm, "[%H:%M:%S]");
	std::string console_str = oss.str() + std::string(str) + "\n";
	m_buffer.append(console_str.c_str());
}
