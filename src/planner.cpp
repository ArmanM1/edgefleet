#include "edgefleet/planner.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>
#include <tuple>

namespace edgefleet {

void WeightedGraph::add_node(GraphNode node) {
  nodes_.insert_or_assign(node.id, node);
  adjacency_.try_emplace(node.id);
}

void WeightedGraph::add_undirected_edge(int from, int to, double cost,
                                        std::uint32_t required_capabilities) {
  if (!contains(from) || !contains(to)) {
    throw std::invalid_argument("edge endpoint does not exist");
  }
  if (!(cost > 0.0) || !std::isfinite(cost)) {
    throw std::invalid_argument("edge cost must be finite and positive");
  }
  adjacency_[from].push_back({to, cost, required_capabilities});
  adjacency_[to].push_back({from, cost, required_capabilities});
  const auto by_destination = [](const GraphEdge& left, const GraphEdge& right) {
    return std::tie(left.to, left.cost, left.required_capabilities) <
           std::tie(right.to, right.cost, right.required_capabilities);
  };
  std::sort(adjacency_[from].begin(), adjacency_[from].end(), by_destination);
  std::sort(adjacency_[to].begin(), adjacency_[to].end(), by_destination);
}

void WeightedGraph::block_edge(int from, int to) {
  blocked_.emplace(std::min(from, to), std::max(from, to));
}

void WeightedGraph::unblock_edge(int from, int to) {
  blocked_.erase({std::min(from, to), std::max(from, to)});
}

bool WeightedGraph::is_blocked(int from, int to) const {
  return blocked_.contains({std::min(from, to), std::max(from, to)});
}

const GraphNode& WeightedGraph::node(int id) const {
  return nodes_.at(id);
}

const std::vector<GraphEdge>& WeightedGraph::neighbors(int id) const {
  return adjacency_.at(id);
}

bool WeightedGraph::contains(int id) const {
  return nodes_.contains(id);
}

std::size_t WeightedGraph::size() const {
  return nodes_.size();
}

WeightedGraph make_grid_graph(int width, int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("grid dimensions must be positive");
  }
  WeightedGraph graph;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      graph.add_node({y * width + x, static_cast<double>(x), static_cast<double>(y)});
    }
  }
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const int id = y * width + x;
      if (x + 1 < width) {
        graph.add_undirected_edge(id, id + 1, 1.0);
      }
      if (y + 1 < height) {
        graph.add_undirected_edge(id, id + width, 1.0);
      }
    }
  }
  return graph;
}

AStarPlanner::AStarPlanner(double battery_reserve_percent)
    : reserve_(battery_reserve_percent) {
  if (reserve_ < 0.0 || reserve_ > 100.0) {
    throw std::invalid_argument("battery reserve must be in [0, 100]");
  }
}

Route AStarPlanner::plan(const WeightedGraph& graph, int start, int goal,
                         std::uint32_t capabilities,
                         double battery_percent) const {
  Route result;
  if (!graph.contains(start) || !graph.contains(goal)) {
    result.status = "invalid_endpoint";
    result.constraints.emplace_back("start_or_goal_missing");
    return result;
  }

  const auto heuristic = [&graph, goal](int current) {
    const auto& left = graph.node(current);
    const auto& right = graph.node(goal);
    return std::hypot(left.x - right.x, left.y - right.y);
  };

  using QueueEntry = std::tuple<double, double, int>;
  std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<>> open;
  std::map<int, double> costs;
  std::map<int, int> parent;
  costs[start] = 0.0;
  open.emplace(heuristic(start), 0.0, start);

  while (!open.empty()) {
    const auto [estimated_total, current_cost, current] = open.top();
    static_cast<void>(estimated_total);
    open.pop();
    const auto known = costs.find(current);
    if (known == costs.end() || current_cost > known->second) {
      continue;
    }
    if (current == goal) {
      break;
    }
    for (const auto& edge : graph.neighbors(current)) {
      if (graph.is_blocked(current, edge.to)) {
        continue;
      }
      if ((capabilities & edge.required_capabilities) != edge.required_capabilities) {
        continue;
      }
      const double candidate = current_cost + edge.cost;
      const auto existing = costs.find(edge.to);
      if (existing == costs.end() || candidate < existing->second) {
        costs[edge.to] = candidate;
        parent[edge.to] = current;
        open.emplace(candidate + heuristic(edge.to), candidate, edge.to);
      }
    }
  }

  const auto goal_cost = costs.find(goal);
  if (goal_cost == costs.end()) {
    result.status = "no_route";
    result.constraints.emplace_back("blocked_or_capability_constrained");
    return result;
  }

  // The synthetic energy model spends one percentage point per graph cost unit.
  if (battery_percent - goal_cost->second < reserve_) {
    result.status = "battery_reserve_violation";
    result.constraints.emplace_back("battery_reserve");
    result.total_cost = goal_cost->second;
    return result;
  }

  result.total_cost = goal_cost->second;
  result.status = "ok";
  for (int current = goal;; current = parent.at(current)) {
    result.nodes.push_back(current);
    if (current == start) {
      break;
    }
  }
  std::reverse(result.nodes.begin(), result.nodes.end());
  return result;
}

}  // namespace edgefleet
