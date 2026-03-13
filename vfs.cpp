#include "vfs.h"
#include <algorithm>
#include <stdexcept>
#include <sstream>

std::vector<std::string> VFS::splitPath(const std::string& path) {
    std::vector<std::string> parts;
    std::istringstream ss(path);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") { if (!parts.empty()) parts.pop_back(); }
        else              parts.push_back(seg);
    }
    return parts;
}

VNodePtr VFS::nodeAt(const std::string& abspath) const {
    auto parts = splitPath(abspath);
    VNodePtr cur = root_;
    for (auto& p : parts) {
        if (cur->kind != NodeKind::DIR) return nullptr;
        auto it = cur->children.find(p);
        if (it == cur->children.end()) return nullptr;
        cur = it->second;
    }
    return cur;
}

VFS::VFS() {
    root_       = std::make_shared<VNode>();
    root_->name = "/";
    root_->kind = NodeKind::DIR;
    cwd_        = "/";
}

std::string VFS::resolve(const std::string& path) const {
    if (path.empty()) return cwd_;
    std::string base = (path[0] == '/') ? path : (cwd_ == "/" ? "/" : cwd_ + "/") + path;
    auto parts = splitPath(base);
    if (parts.empty()) return "/";
    std::string abs;
    for (auto& p : parts) abs += "/" + p;
    return abs;
}

VNodePtr VFS::stat (const std::string& a) const { return nodeAt(a); }
bool VFS::isDir (const std::string& a) const { auto n=nodeAt(a); return n && n->kind==NodeKind::DIR;  }
bool VFS::isFile(const std::string& a) const { auto n=nodeAt(a); return n && n->kind==NodeKind::FILE; }

bool VFS::cd(const std::string& abspath) {
    if (!isDir(abspath)) return false;
    auto parts = splitPath(abspath);
    if (parts.empty()) { cwd_ = "/"; return true; }
    cwd_.clear();
    for (auto& p : parts) cwd_ += "/" + p;
    return true;
}

std::string VFS::read(const std::string& abspath) const {
    auto n = nodeAt(abspath);
    if (!n || n->kind != NodeKind::FILE) throw std::runtime_error("Not a file: "+abspath);
    return n->content;
}

std::vector<std::pair<std::string,NodeKind>> VFS::list(const std::string& abspath) const {
    auto n = nodeAt(abspath);
    if (!n || n->kind != NodeKind::DIR) throw std::runtime_error("Not a directory: "+abspath);
    std::vector<std::pair<std::string,NodeKind>> out;
    for (auto& kv : n->children) out.push_back({kv.first, kv.second->kind});
    std::sort(out.begin(), out.end(), [](auto& a, auto& b){
        if (a.second != b.second) return a.second == NodeKind::DIR;
        return a.first < b.first;
    });
    return out;
}

void VFS::mkdir(const std::string& abspath) {
    auto parts = splitPath(abspath);
    VNodePtr cur = root_;
    for (auto& p : parts) {
        auto it = cur->children.find(p);
        if (it == cur->children.end()) {
            auto nd = std::make_shared<VNode>(); nd->name=p; nd->kind=NodeKind::DIR;
            cur->children[p] = nd; cur = nd;
        } else cur = it->second;
    }
}

void VFS::mkfile(const std::string& abspath, const std::string& content) {
    auto parts = splitPath(abspath);
    if (parts.empty()) return;
    std::string parent="/";
    for (size_t i=0; i+1<parts.size(); ++i) parent += parts[i]+"/";
    mkdir(parent);
    VNodePtr cur = root_;
    for (size_t i=0; i+1<parts.size(); ++i) cur = cur->children[parts[i]];
    auto nd = std::make_shared<VNode>(); nd->name=parts.back(); nd->kind=NodeKind::FILE; nd->content=content;
    cur->children[parts.back()] = nd;
}

// ── v0.2 methods ──────────────────────────────────────────────────────────────

void VFS::createFile(const std::string& abspath, const std::string& content) {
    // Resolve parent directory first
    auto parts = splitPath(abspath);
    if (parts.empty()) throw std::runtime_error("Invalid path: " + abspath);

    // Parent must exist and be a directory
    std::string parentAbs = "/";
    for (size_t i = 0; i + 1 < parts.size(); ++i) parentAbs += parts[i] + "/";
    VNodePtr parent = nodeAt(parentAbs);
    if (!parent || parent->kind != NodeKind::DIR)
        throw std::runtime_error("No such directory: " + parentAbs);

    // Must not already exist
    const std::string& name = parts.back();
    if (parent->children.count(name))
        throw std::runtime_error("Already exists: " + abspath);

    auto nd = std::make_shared<VNode>();
    nd->name    = name;
    nd->kind    = NodeKind::FILE;
    nd->content = content;
    parent->children[name] = nd;
}

void VFS::writeFile(const std::string& abspath, const std::string& content) {
    VNodePtr n = nodeAt(abspath);
    if (!n)                        throw std::runtime_error("No such file: " + abspath);
    if (n->kind != NodeKind::FILE) throw std::runtime_error("Not a file: "   + abspath);
    n->content = content;
}

void VFS::deleteNode(const std::string& abspath) {
    auto parts = splitPath(abspath);
    if (parts.empty()) throw std::runtime_error("Cannot delete root");

    // Walk to parent
    VNodePtr parent = root_;
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        auto it = parent->children.find(parts[i]);
        if (it == parent->children.end() || it->second->kind != NodeKind::DIR)
            throw std::runtime_error("No such path: " + abspath);
        parent = it->second;
    }

    const std::string& name = parts.back();
    auto it = parent->children.find(name);
    if (it == parent->children.end())
        throw std::runtime_error("No such file or directory: " + abspath);

    // Guard: refuse to delete a non-empty directory
    auto& target = it->second;
    if (target->kind == NodeKind::DIR && !target->children.empty())
        throw std::runtime_error("Directory not empty: " + abspath);

    // Guard: refuse to delete cwd or any ancestor of cwd
    if (isDir(abspath)) {
        std::string check = cwd_;
        // check == abspath or check starts with abspath + "/"
        if (check == abspath ||
            check.substr(0, abspath.size() + 1) == abspath + "/")
            throw std::runtime_error("Cannot delete current working directory: " + abspath);
    }

    parent->children.erase(it);
}
