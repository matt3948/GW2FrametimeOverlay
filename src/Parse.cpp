///----------------------------------------------------------------------------------------------------
/// Name         :  Parse.cpp
/// Description  :  See Parse.h.
///----------------------------------------------------------------------------------------------------

#include "Parse.h"

#include <cctype>
#include <cstdlib>
#include <map>
#include <sstream>

namespace Parse
{
	namespace
	{
		constexpr double USER_HZ = 100.0;

		std::string Lower(std::string s)
		{
			for (char& c : s) c = (char)std::tolower((unsigned char)c);
			return s;
		}

		// XML attribute names are matched without regard to case: GW2 writes Name= and Value=.
		const std::string* FindAttr(const std::map<std::string, std::string>& attrs, const std::string& name)
		{
			const std::string want = Lower(name);
			for (const auto& kv : attrs)
				if (Lower(kv.first) == want) return &kv.second;
			return nullptr;
		}

		std::map<std::string, std::string> ParseAttributes(const std::string& s)
		{
			std::map<std::string, std::string> out;
			size_t i = 0;
			while (i < s.size())
			{
				while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
				const size_t eq = s.find('=', i);
				if (eq == std::string::npos) break;
				const std::string key = Trim(s.substr(i, eq - i));
				size_t q = eq + 1;
				while (q < s.size() && std::isspace((unsigned char)s[q])) ++q;
				if (q >= s.size()) break;
				const char quote = s[q];
				if (quote != '"' && quote != '\'') break;
				const size_t end = s.find(quote, q + 1);
				if (end == std::string::npos) break;
				if (!key.empty()) out[key] = s.substr(q + 1, end - q - 1);
				i = end + 1;
			}
			return out;
		}
	}

	std::string Trim(const std::string& s)
	{
		const char* ws = " \t\r\n";
		const size_t b = s.find_first_not_of(ws);
		if (b == std::string::npos) return {};
		const size_t e = s.find_last_not_of(ws);
		return s.substr(b, e - b + 1);
	}

	bool ParseDouble(const std::string& s, double& out)
	{
		const std::string t = Trim(s);
		if (t.empty()) return false;
		char* end = nullptr;
		const double v = std::strtod(t.c_str(), &end);
		if (end == t.c_str() || *end != '\0') return false;
		out = v;
		return true;
	}

	std::unordered_map<std::string, uint64_t> Meminfo(const std::string& text)
	{
		std::unordered_map<std::string, uint64_t> out;
		std::istringstream in(text);
		std::string line;
		while (std::getline(in, line))
		{
			const size_t colon = line.find(':');
			if (colon == std::string::npos) continue;
			const std::string key = Trim(line.substr(0, colon));
			std::istringstream value(line.substr(colon + 1));
			unsigned long long v = 0;
			if (value >> v) out[key] = (uint64_t)v;
		}
		return out;
	}

	std::unordered_map<std::string, std::string> OsRelease(const std::string& text)
	{
		std::unordered_map<std::string, std::string> out;
		std::istringstream in(text);
		std::string line;
		while (std::getline(in, line))
		{
			const size_t eq = line.find('=');
			if (eq == std::string::npos) continue;
			std::string value = Trim(line.substr(eq + 1));
			if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
				value = value.substr(1, value.size() - 2);
			out[Trim(line.substr(0, eq))] = value;
		}
		return out;
	}

	std::string CpuModel(const std::string& text)
	{
		const std::string key = "model name";
		const size_t p = text.find(key);
		if (p == std::string::npos) return {};
		const size_t colon = text.find(':', p + key.size());
		if (colon == std::string::npos) return {};
		const size_t eol = text.find('\n', colon);
		return Trim(text.substr(colon + 1, eol == std::string::npos ? std::string::npos : eol - colon - 1));
	}

	bool StatCpuTicks(const std::string& text, uint64_t& outTicks)
	{
		const size_t rp = text.rfind(')');
		if (rp == std::string::npos) return false;

		std::istringstream in(text.substr(rp + 1));
		std::vector<std::string> f;
		for (std::string tok; in >> tok;) f.push_back(tok);

		// f[0] is field 3 (state). utime is field 14 -> f[11], stime is field 15 -> f[12].
		if (f.size() < 13) return false;
		try
		{
			outTicks = std::stoull(f[11]) + std::stoull(f[12]);
		}
		catch (...)
		{
			return false;
		}
		return true;
	}

	int64_t MaxOpenFilesSoft(const std::string& text)
	{
		const std::string key = "Max open files";
		const size_t p = text.find(key);
		if (p == std::string::npos) return -1;
		std::istringstream in(text.substr(p + key.size()));
		std::string soft;
		in >> soft;
		if (soft == "unlimited") return (int64_t)1 << 40;
		try
		{
			return std::stoll(soft);
		}
		catch (...)
		{
			return -1;
		}
	}

	std::string BracketedChoice(const std::string& text)
	{
		const size_t open = text.find('[');
		const size_t close = text.find(']', open == std::string::npos ? 0 : open);
		if (open == std::string::npos || close == std::string::npos || close < open) return {};
		return text.substr(open + 1, close - open - 1);
	}

	std::unordered_map<std::string, std::string> KeyValueLines(const std::string& text)
	{
		std::unordered_map<std::string, std::string> out;
		std::istringstream in(text);
		std::string line;
		while (std::getline(in, line))
		{
			const size_t eq = line.find('=');
			if (eq == std::string::npos) continue;
			out[Trim(line.substr(0, eq))] = Trim(line.substr(eq + 1));
		}
		return out;
	}

	std::vector<SettingEntry> SettingsXml(const std::string& text)
	{
		std::vector<SettingEntry> out;
		size_t pos = 0;
		while (true)
		{
			const size_t lt = text.find('<', pos);
			if (lt == std::string::npos) break;
			const size_t gt = text.find('>', lt);
			if (gt == std::string::npos) break;
			pos = gt + 1;

			std::string body = text.substr(lt + 1, gt - lt - 1);
			if (body.empty() || body[0] == '?' || body[0] == '!' || body[0] == '/') continue;
			if (body.back() == '/') body.pop_back();

			const size_t sp = body.find_first_of(" \t\r\n");
			const std::string tag = sp == std::string::npos ? body : body.substr(0, sp);
			const auto attrs = ParseAttributes(sp == std::string::npos ? std::string() : body.substr(sp));

			std::string inner;
			const size_t next = text.find('<', pos);
			if (next != std::string::npos) inner = Trim(text.substr(pos, next - pos));

			// <ENUM> lists the choices an option can take, not the value in use. Skip them.
			if (Lower(tag) == "enum") continue;

			const std::string* nameAttr = FindAttr(attrs, "name");
			const std::string* valueAttr = FindAttr(attrs, "value");
			if (nameAttr)
			{
				out.push_back({ *nameAttr, valueAttr ? *valueAttr : inner });
			}
			else if (valueAttr)
			{
				out.push_back({ tag, *valueAttr });
			}
			else if (!attrs.empty())
			{
				for (const auto& [k, v] : attrs) out.push_back({ tag + "." + k, v });
			}
			else if (!inner.empty())
			{
				out.push_back({ tag, inner });
			}
		}
		return out;
	}

	double CpuPercent(uint64_t deltaTicks, double wallSeconds)
	{
		if (wallSeconds <= 0.0) return 0.0;
		const double cpuSeconds = (double)deltaTicks / USER_HZ;
		return cpuSeconds / wallSeconds * 100.0;
	}
}
