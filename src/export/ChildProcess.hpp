#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace gravity {

// Another program running in the background, without a window. It ends with this object, or if this program ends.
class ChildProcess {
public:
    // Arguments are UTF-8 and reach the program exactly as they are; no shell reads them.
    static std::optional<ChildProcess> Start(const std::filesystem::path& program, const std::vector<std::string>& arguments,
                                             const std::filesystem::path& folder, std::string& outError);
    ChildProcess(ChildProcess&&) noexcept;
    ChildProcess& operator=(ChildProcess&&) noexcept;
    ~ChildProcess();

    std::string Read();             // what it has printed since the last call, errors included; never waits
    std::optional<int> ExitCode();  // nothing while it runs

private:
    struct Handles;
    explicit ChildProcess(std::unique_ptr<Handles> handles);
    std::unique_ptr<Handles> handles_;
};

// Programs named by the user, beside this one, on the PATH, or where their installers put them. Empty if not found.
std::filesystem::path FindFfmpeg(const std::filesystem::path& chosen);
std::filesystem::path FindBlender(const std::filesystem::path& chosen);

}
