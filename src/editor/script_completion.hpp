#pragma once
#include <algorithm>
#include <cctype>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// Small authoring-only completion index. Never executes project code and does
// not claim Luau's scope/control-flow analysis or arbitrary table inference.
namespace ScriptCompletion {
inline std::string fold(std::string_view value) {
    std::string result(value);
    for (auto& c : result) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}
inline bool startsWith(std::string_view name, std::string_view prefix) {
    return name.size() >= prefix.size() && fold(name.substr(0, prefix.size())) == fold(prefix);
}
struct Member {
    std::string name, signature, result;
};
class Types {
    std::map<std::string, std::vector<Member>> members_;
    std::vector<std::string> projectTypes_;

  public:
    void clearProjectTypes() {
        for (const auto& name : projectTypes_) {
            members_.erase(name);
        }
        projectTypes_.clear();
    }
    void addProjectType(const std::string& name, std::vector<Member> members) {
        if (members_.count(name)) {
            return;
        }
        members_[name] = std::move(members);
        projectTypes_.push_back(name);
    }
    void load(const char* definitions) {
        std::istringstream input(definitions);
        const std::regex block(R"(^\s*declare extern type (\w+) with\s*$)");
        const std::regex method(R"(^\s*function (\w+)\(.*\)\s*:\s*(\w+))");
        const std::regex field(R"(^\s*(\w+)\s*:\s*(.*))");
        const std::regex vector(R"(^export type (Vector2|Vector3|Quaternion) =)");
        std::string line, type;
        std::smatch match;
        while (std::getline(input, line)) {
            if (std::regex_search(line, match, vector)) {
                auto& fields = members_[match[1].str()];
                for (auto name : {"x", "y", "z", "w"}) {
                    if ((name[0] == 'z' && match[1] == "Vector2") ||
                        (name[0] == 'w' && match[1] != "Quaternion")) {
                        continue;
                    }
                    fields.push_back({name, std::string(name) + ": number", "number"});
                }
            }
            if (std::regex_match(line, match, block)) {
                type = match[1];
                if (type.size() > 5 && type.compare(type.size() - 5, 5, "Token") == 0) {
                    type.resize(type.size() - 5);
                }
                members_[type];
            } else if (line == "end") {
                type.clear();
            } else if (!type.empty() && std::regex_search(line, match, method)) {
                members_[type].push_back(
                    {match[1], type + "." + line.substr(line.find("function ") + 9), match[2]});
            } else if (!type.empty() && std::regex_search(line, match, field)) {
                members_[type].push_back(
                    {match[1], type + "." + line.substr(line.find_first_not_of(" \t")), match[2]});
            }
        }
        // Static factories are declared as tables rather than extern methods.
        members_["GameObject"].push_back(
            {"new", "GameObject.new(name: string): GameObject", "GameObject"});
        members_["GameObject"].push_back(
            {"find", "GameObject.find(name: string): GameObject?", "GameObject"});
    }
    std::string canonical(const std::string& name) const {
        auto key = fold(name);
        const auto end = key.find_first_of("? |\t\r\n");
        if (end != key.npos) {
            key.resize(end);
        }
        for (const auto& item : members_) {
            if (fold(item.first) == key) {
                return item.first;
            }
        }
        return {};
    }
    const auto& all() const {
        return members_;
    }
    const std::vector<Member>* members(const std::string& type) const {
        const auto it = members_.find(type);
        return it == members_.end() ? nullptr : &it->second;
    }
    // Remove strings and comments while preserving offsets/newlines, preventing
    // examples in comments from masquerading as variable assignments.
    static std::string codeOnly(std::string source) {
        auto blank = [&](std::size_t a, std::size_t b) {
            for (; a < b; ++a) {
                if (source[a] != '\n') {
                    source[a] = ' ';
                }
            }
        };
        for (std::size_t i = 0; i < source.size();) {
            const auto start = i;
            const bool comment = source.compare(i, 2, "--") == 0;
            if (comment) {
                i += 2;
            }
            if (i == source.size()) {
                blank(start, i);
                break;
            }
            if (source[i] == '[') {
                auto open = i + 1;
                while (open < source.size() && source[open] == '=') {
                    ++open;
                }
                if (open < source.size() && source[open] == '[') {
                    const auto close = "]" + std::string(open - i - 1, '=') + "]";
                    const auto end = source.find(close, open + 1);
                    i = end == source.npos ? source.size() : end + close.size();
                    blank(start, i);
                    continue;
                }
            }
            if (comment) {
                const auto end = source.find('\n', i);
                i = end == source.npos ? source.size() : end;
                blank(start, i);
            } else if (source[i] == '\'' || source[i] == '"' || source[i] == '`') {
                const char quote = source[i++];
                while (i < source.size()) {
                    if (source[i] == '\\') {
                        i = std::min(source.size(), i + 2);
                    } else if (source[i++] == quote) {
                        break;
                    }
                }
                blank(start, i);
            } else {
                ++i;
            }
        }
        return source;
    }
    std::string infer(const std::string& expression,
                      const std::map<std::string, std::string>& variables) const {
        std::smatch match;
        static const std::regex cast(R"(::\s*(\w+)\??\s*$)");
        static const std::regex component(
            R"((?:getComponent|getComponentInParent|getComponentInChildren|findComponentInParent|findComponentInChildren|addComponent)\s*\(\s*(\w+)\s*\))");
        static const std::regex object(
            R"((?:GameObject\s*[.:]\s*(?:new|find)|Camera\s*[.:]\s*(?:new|getActive)|\b(?:spawn|createCamera|getActiveCamera))\s*\()");
        static const std::regex identifier(R"(^\s*(\w+)\s*$)");
        static const std::regex member(R"(^\s*(\w+)\s*[.:]\s*(\w+)\s*(?:\(.*\))?\s*$)");
        if (std::regex_search(expression, match, cast)) {
            return canonical(match[1]);
        }
        if (std::regex_search(expression, match, component)) {
            return canonical(match[1]);
        }
        if (std::regex_search(expression, object)) {
            return "GameObject";
        }
        if (std::regex_match(expression, match, identifier)) {
            const std::string name = match[1];
            if (name == "self") {
                return "GameObject";
            }
            const auto it = variables.find(name);
            return it == variables.end() ? canonical(name) : it->second;
        }
        if (std::regex_match(expression, match, member)) {
            const std::string receiver = match[1];
            const auto it = variables.find(receiver);
            const auto type = receiver == "self"      ? "GameObject"
                              : it != variables.end() ? it->second
                                                      : canonical(receiver);
            if (const auto* items = members(type)) {
                for (const auto& item : *items) {
                    if (item.name == match[2]) {
                        return canonical(item.result);
                    }
                }
            }
        }
        return {};
    }
    std::map<std::string, std::string> variables(const std::string& code) const {
        std::map<std::string, std::string> result;
        // Annotations include local declarations and typed function parameters.
        // Assignments include plain exports, aliases, casts and component lookups.
        static const std::regex binding(
            R"(\b(\w+)\s*(?::\s*(\w+)\??)?\s*=(?!=)\s*([^\n;]+)|\b(\w+)\s*:\s*(\w+)\??)");
        for (std::sregex_iterator it(code.begin(), code.end(), binding), end; it != end; ++it) {
            const auto& m = *it;
            if (m[1].matched) {
                auto type = m[2].matched ? canonical(m[2]) : infer(m[3], result);
                result[m[1]] = std::move(type); // Unknown reassignment invalidates stale inference.
            } else {
                auto type = canonical(m[5]);
                if (!type.empty()) {
                    result[m[4]] = std::move(type);
                }
            }
        }
        return result;
    }
};
} // namespace ScriptCompletion
