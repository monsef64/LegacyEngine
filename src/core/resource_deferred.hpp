#pragma once
#include <exception>
namespace ResourceBudget {
// Transient admission backpressure. Callers preserve staging and retry next frame.
class Deferred : public std::exception {
  public:
    const char* what() const noexcept override {
        return "Streaming/cache work deferred until next frame";
    }
};
} // namespace ResourceBudget
