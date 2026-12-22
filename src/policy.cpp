#include "policy.hpp"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>

#include "pathutil.hpp"

namespace {

std::string canonicalOrLexical(const std::string& path) {
    char buf[PATH_MAX];
    if (realpath(path.c_str(), buf) != nullptr) return std::string(buf);
    return path;
}

std::string resolveDir(const std::string& path) {
    char buf[PATH_MAX];
    if (realpath(path.c_str(), buf) != nullptr) return std::string(buf);
    return std::string();
}

}  // namespace

Policy::Policy(std::vector<std::string> roots,
               std::function<bool(const std::string&)> isMounted,
               const std::string& externalMountPoint)
    : mounted_(std::move(isMounted)) {
    std::string external =
        pathutil::normalizeAbsolute(externalMountPoint.empty() ? "/media/external" : externalMountPoint, "/");
    for (const auto& r : roots) {
        if (r.empty()) continue;
        Rule rule;
        rule.lexical = pathutil::normalizeAbsolute(r, "/");
        rule.canonical = canonicalOrLexical(rule.lexical);
        rule.requireMount = (rule.lexical == external);
        bool duplicate = false;
        for (const auto& existing : rules_) {
            if (existing.lexical == rule.lexical) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) rules_.push_back(rule);
    }
    // Mais especifico primeiro.
    std::sort(rules_.begin(), rules_.end(), [](const Rule& a, const Rule& b) {
        return a.lexical.size() > b.lexical.size();
    });
    for (size_t i = 0; i < rules_.size(); ++i) {
        if (i) rootsSummary_ += " e ";
        rootsSummary_ += rules_[i].lexical;
    }
    if (rootsSummary_.empty()) rootsSummary_ = "(nenhuma)";
}

bool Policy::isMounted(const std::string& mountPoint) const {
    return mounted_ ? mounted_(mountPoint) : true;
}

bool Policy::isWritable(const std::string& absPath, std::string& reason) const {
    std::string norm = pathutil::normalizeAbsolute(absPath, "/");
    const Rule* match = nullptr;
    for (const auto& rule : rules_) {
        if (pathutil::isUnder(norm, rule.lexical)) {
            match = &rule;
            break;
        }
    }
    if (!match) {
        reason = "Somente leitura: fora de " + rootsSummary_ + ".";
        return false;
    }
    if (match->requireMount && !isMounted(match->lexical)) {
        reason = "Cartao TF-2 nao esta montado.";
        return false;
    }
    std::string parent = pathutil::parent(norm);
    std::string realParent = resolveDir(parent);
    if (realParent.empty()) {
        reason = "Pasta de destino nao encontrada.";
        return false;
    }
    std::string realRoot = canonicalOrLexical(match->lexical);
    if (!pathutil::isUnder(realParent, realRoot)) {
        reason = "Somente leitura: caminho fora da area permitida.";
        return false;
    }
    return true;
}
