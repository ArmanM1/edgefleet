#pragma once

#include "edgefleet/types.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace edgefleet {

struct GraphNode {
  int id{};
  double x{};
  double y{};
};

struct GraphEdge {
  int to{};
  double cost{};
  std::uint32_t required_capabilities{};
};

class WeightedGraph {
 public:
  void add_node(GraphNode node);
  void add_undirected_edge(int from, int to, double cost,
                           std::uint32_t required_capabilities = 0);
  void block_edge(int from, int to);
  void unblock_edge(int from, int to);
  [[nodiscard]] bool is_blocked(int from, int to) const;
  [[nodiscard]] const GraphNode& node(int id) const;
  [[nodiscard]] const std::vector<GraphEdge>& neighbors(int id) const;
  [[nodiscard]] bool contains(int id) const;
  [[nodiscard]] std::size_t size() const;

 private:
  std::map<int, GraphNode> nodes_;
  std::map<int, std::vector<GraphEdge>> adjacency_;
  std::set<std::pair<int, int>> blocked_;
};

WeightedGraph make_grid_graph(int width, int height);

class AStarPlanner {
 public:
  explicit AStarPlanner(double battery_reserve_percent = 10.0);
  [[nodiscard]] Route plan(const WeightedGraph& graph, int start, int goal,
                           std::uint32_t capabilities,
                           double battery_percent) const;

 private:
  double reserve_;
};

}  // namespace edgefleet
