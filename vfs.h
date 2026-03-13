#pragma once
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>

enum class NodeKind { FILE, DIR };

struct VNode {
    std::string name;
    NodeKind    kind;
    std::string content;
    std::unordered_map<std::string, std::shared_ptr<VNode>> children;
};
using VNodePtr = std::shared_ptr<VNode>;

class VFS {
public:
    VFS();

    std::string cwd() const { return cwd_; }
    std::string resolve(const std::string& path) const;

    VNodePtr stat  (const std::string& abs) const;
    bool     isDir (const std::string& abs) const;
    bool     isFile(const std::string& abs) const;
    bool     cd    (const std::string& abs);
    std::string read(const std::string& abs) const;

    std::vector<std::pair<std::string, NodeKind>> list(const std::string& abs) const;

    void mkdir (const std::string& abs);
    void mkfile(const std::string& abs, const std::string& content);

    // v0.2 additions
    // createFile: fails (throws) if node already exists
    void createFile(const std::string& abs, const std::string& content = "");
    // writeFile: overwrites content of an existing file (throws if not a file)
    void writeFile (const std::string& abs, const std::string& content);
    // deleteNode: removes a file or empty directory (throws on error)
    void deleteNode(const std::string& abs);

private:
    VNodePtr    root_;
    std::string cwd_;

    VNodePtr nodeAt(const std::string& abs) const;
    static std::vector<std::string> splitPath(const std::string& p);
};
