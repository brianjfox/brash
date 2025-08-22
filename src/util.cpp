#include "util.hpp"
#include "expansion.hpp"

#include <vector>
#include <string>

namespace NewShell {

extern int last_status_global; // forward decl for expansion context

static void brace_expand_one(const std::string& s, std::vector<std::string>& out) {
    size_t l = s.find('{');
    if (l == std::string::npos) { out.push_back(s); return; }
    size_t r = s.find('}', l+1);
    if (r == std::string::npos) { out.push_back(s); return; }
    std::string pre = s.substr(0, l);
    std::string body = s.substr(l+1, r - (l+1));
    std::string post = s.substr(r+1);
    size_t pos = 0; while (pos <= body.size()) {
        size_t comma = body.find(',', pos);
        std::string part = body.substr(pos, (comma == std::string::npos) ? std::string::npos : (comma - pos));
        brace_expand_one(pre + part + post, out);
        if (comma == std::string::npos) break; pos = comma + 1;
    }
}

static std::vector<std::string> ifs_split(const std::string& s) {
    const char* ifs_env = getenv("IFS");
    std::string ifs = ifs_env ? ifs_env : " \t\n";
    auto isifs = [&](char c){ return ifs.find(c) != std::string::npos; };
    std::vector<std::string> fields; std::string cur;
    for (char c : s) {
        if (isifs(c)) { if (!cur.empty()) { fields.push_back(cur); cur.clear(); } }
        else cur.push_back(c);
    }
    if (!cur.empty()) fields.push_back(cur);
    if (fields.empty()) fields.push_back("");
    return fields;
}

std::vector<std::string> Util::expand_words(const std::vector<std::string>& in) {
    std::vector<std::string> out;
    // brace expansion first
    std::vector<std::string> braced;
    for (auto s : in) brace_expand_one(s, braced);
    for (auto s : braced) {
        s = Expansion::arithmetic(s);
        s = Expansion::command_subst(s);
        s = Expansion::tilde(s);
        s = Expansion::variables(s, last_status_global);
        auto fields = ifs_split(s);
        for (auto& f : fields) {
            auto globs = Expansion::glob(f);
            out.insert(out.end(), globs.begin(), globs.end());
        }
    }
    return out;
}

}


