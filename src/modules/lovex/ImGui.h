#pragma once

#include "common/Object.h"

#include <memory>
#include <string>

namespace love
{
namespace lovex
{

class ImGuiContext : public Object
{
public:
	static love::Type type;

	struct Settings
	{
		std::string font;
		double fontSize = 16.0;
		std::string theme = "dark";
		bool input = true;
	};

	ImGuiContext(const Settings &settings);
	~ImGuiContext() override;

	void beginFrame(double dt);
	void render();

	bool isFrameActive() const;

	void setInputEnabled(bool enabled);
	bool isInputEnabled() const;

	void setCurrentContext() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

} // lovex
} // love
