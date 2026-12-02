#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace themepkg::pfs {

// In-memory filesystem model for the outer PFS. This stage deliberately does
// not serialize dinodes/FPT blocks; physical layout is handled in Stage 3B.3.
enum class TreeNodeType : uint8_t { Directory = 1, File = 2 };

struct TreeNode {
    uint32_t inode_number = 0;
    uint32_t parent_inode = 0;
    TreeNodeType type = TreeNodeType::Directory;
    std::string name;
    std::string path;                 // relative to the PFS root, '/' separated
    uint64_t file_size = 0;           // meaningful for files
    std::vector<uint32_t> children;   // indices into PfsTree::nodes
};

struct FlatPathEntry {
    uint32_t inode_number = 0;
    std::string path;
};

struct PfsTree {
    std::vector<TreeNode> nodes;      // index 0 is the root directory
    std::vector<FlatPathEntry> flat_paths;
};

struct TreeFile {
    std::string path;
    uint64_t size = 0;
};

// Builds a deterministic tree from relative paths. Missing parent directories
// are created automatically. Duplicate paths and file/directory collisions fail.
PfsTree build_pfs_tree(const std::vector<TreeFile>& files);

// Creates the outer-PFS tree used by LibOrbisPkg's package layout:
// /uroot/pfs_image.dat. The PFSC wrapper is the file's payload.
PfsTree build_outer_pfs_tree(uint64_t pfsc_size);

// Returns direct child nodes sorted by ASCII name; validates the index.
std::vector<uint32_t> sorted_children(const PfsTree& tree, uint32_t node_index);

} // namespace themepkg::pfs
