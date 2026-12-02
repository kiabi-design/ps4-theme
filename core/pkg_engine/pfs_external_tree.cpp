#include "pfs_external_tree.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace themepkg::pfs {
namespace {

void validate_component(const std::string& component) {
    if (component.empty() || component == "." || component == "..")
        throw std::invalid_argument("PFS path contains an empty or traversal component");
    if (component.size() > 255)
        throw std::invalid_argument("PFS path component exceeds 255 bytes");
    for (unsigned char ch : component) {
        if (ch == 0 || ch > 0x7f || ch == '\\' || ch == ':')
            throw std::invalid_argument("PFS paths must use ASCII components and forward slashes");
    }
}

std::vector<std::string> split_path(const std::string& path) {
    if (path.empty() || path.front() == '/' || path.back() == '/')
        throw std::invalid_argument("PFS path must be relative and cannot end with '/'");
    std::vector<std::string> parts;
    size_t start = 0;
    while (start < path.size()) {
        const size_t slash = path.find('/', start);
        const size_t end = slash == std::string::npos ? path.size() : slash;
        std::string part = path.substr(start, end - start);
        validate_component(part);
        parts.push_back(std::move(part));
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return parts;
}

std::string join_path(const std::string& parent, const std::string& name) {
    return parent.empty() ? name : parent + "/" + name;
}

} // namespace

PfsTree build_pfs_tree(const std::vector<TreeFile>& files) {
    PfsTree tree;
    TreeNode root;
    root.inode_number = 1;
    root.parent_inode = 1;
    root.type = TreeNodeType::Directory;
    tree.nodes.push_back(root);

    std::unordered_map<std::string, uint32_t> by_path;
    by_path.emplace("", 0);

    for (const TreeFile& file : files) {
        if (file.size > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
            throw std::invalid_argument("PFS file size exceeds signed 64-bit range");
        const auto parts = split_path(file.path);
        uint32_t parent_index = 0;
        std::string current;
        for (size_t i = 0; i < parts.size(); ++i) {
            current = join_path(current, parts[i]);
            const bool is_file = i + 1 == parts.size();
            auto found = by_path.find(current);
            if (found != by_path.end()) {
                TreeNode& existing = tree.nodes.at(found->second);
                if (is_file || existing.type != TreeNodeType::Directory)
                    throw std::invalid_argument("Duplicate path or file/directory collision: " + current);
                parent_index = found->second;
                continue;
            }
            if (tree.nodes.size() >= std::numeric_limits<uint32_t>::max() - 1u)
                throw std::length_error("Too many PFS nodes");
            const uint32_t index = static_cast<uint32_t>(tree.nodes.size());
            TreeNode node;
            node.inode_number = index + 1u;
            node.parent_inode = tree.nodes.at(parent_index).inode_number;
            node.type = is_file ? TreeNodeType::File : TreeNodeType::Directory;
            node.name = parts[i];
            node.path = current;
            node.file_size = is_file ? file.size : 0;
            tree.nodes.push_back(std::move(node));
            tree.nodes.at(parent_index).children.push_back(index);
            by_path.emplace(current, index);
            parent_index = index;
        }
    }

    tree.flat_paths.reserve(tree.nodes.size() - 1u);
    for (size_t i = 1; i < tree.nodes.size(); ++i)
        tree.flat_paths.push_back({tree.nodes[i].inode_number, tree.nodes[i].path});
    std::sort(tree.flat_paths.begin(), tree.flat_paths.end(),
              [](const FlatPathEntry& a, const FlatPathEntry& b) {
                  return a.path < b.path;
              });
    return tree;
}

PfsTree build_outer_pfs_tree(uint64_t pfsc_size) {
    return build_pfs_tree({TreeFile{"uroot/pfs_image.dat", pfsc_size}});
}

std::vector<uint32_t> sorted_children(const PfsTree& tree, uint32_t node_index) {
    if (node_index >= tree.nodes.size())
        throw std::out_of_range("PFS tree node index is out of range");
    if (tree.nodes[node_index].type != TreeNodeType::Directory)
        throw std::invalid_argument("Cannot enumerate children of a file");
    auto result = tree.nodes[node_index].children;
    std::sort(result.begin(), result.end(), [&tree](uint32_t a, uint32_t b) {
        return tree.nodes.at(a).name < tree.nodes.at(b).name;
    });
    return result;
}

} // namespace themepkg::pfs
