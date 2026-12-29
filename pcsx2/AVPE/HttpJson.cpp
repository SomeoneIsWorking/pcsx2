// Small JSON field extractors for AVPE's bounded control routes.

#include "AVPE/HttpJson.h"

namespace AVPE::HttpJson
{
	std::optional<std::string> StringField(const std::string& body, const std::string& key)
	{
		const std::string needle = "\"" + key + "\"";
		size_t position = body.find(needle);
		if (position == std::string::npos)
			return std::nullopt;
		position = body.find(':', position + needle.size());
		if (position == std::string::npos)
			return std::nullopt;
		position = body.find('"', position + 1);
		if (position == std::string::npos)
			return std::nullopt;
		const size_t end = body.find('"', position + 1);
		if (end == std::string::npos)
			return std::nullopt;
		return body.substr(position + 1, end - position - 1);
	}
} // namespace AVPE::HttpJson
