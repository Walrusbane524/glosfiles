#pragma once

#include <functional>
#include <string>
#include <vector>

// Controla onde o explorador pode escrever (copiar, mover, apagar, renomear, criar).
// Leitura continua livre. Por padrao so /home/player e /media/external (montado) sao gravaveis.
class Policy {
public:
    Policy(std::vector<std::string> roots, std::function<bool(const std::string&)> isMounted,
           const std::string& externalMountPoint = "/media/external");

    bool isWritable(const std::string& absPath, std::string& reason) const;
    bool isMounted(const std::string& mountPoint) const;
    const std::string& rootsSummary() const { return rootsSummary_; }

private:
    struct Rule {
        std::string lexical;
        std::string canonical;
        bool requireMount = false;
    };
    std::vector<Rule> rules_;
    std::function<bool(const std::string&)> mounted_;
    std::string rootsSummary_;
};
