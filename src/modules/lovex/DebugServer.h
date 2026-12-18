#pragma once

#include <memory>
#include <string>

namespace love
{
namespace lovex
{

class DebugServer : public std::enable_shared_from_this<DebugServer>
{
public:
	DebugServer();
	~DebugServer();

	void start(const std::string &host, int port, int maxClients, size_t maxBodyBytes, bool quiet);
	void stop();
	void update();
	bool isRunning() const;
	int getPort() const;
	std::string getURL() const;

	std::string handleRequest(const std::string &method, const std::string &target, const std::string &body, int &statusOut);

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

} // lovex
} // love
