#ifndef CLASS_VERYA_ACTION_HISTORY
#define CLASS_VERYA_ACTION_HISTORY

#include "Types.h"
#include <mutex>
#include <string>
#include <vector>

namespace verya {

/// A single recorded engine or editor operation for crash diagnostics
struct ActionRecord
{
	uint64 sequence = 0;
	uint64 timestampMs = 0;
	std::string category;
	std::string description;
};

/// Fixed-capacity thread-safe ring buffer of recent engine/editor operations
class ActionHistory
{
  public:
	static constexpr size_t DEFAULT_CAPACITY = 64;

	static ActionHistory &instance();

	/// Records a new action in the ring buffer
	void record(const std::string &category, const std::string &description);

	/// Returns recorded actions ordered from oldest to newest
	std::vector<ActionRecord> snapshot() const;

	/// Formats all recorded actions as human-readable lines
	std::string formatReport() const;

	/// Clears all recorded actions
	void clear();

  private:
	ActionHistory();

	ActionHistory(const ActionHistory &) = delete;
	ActionHistory &operator=(const ActionHistory &) = delete;

	mutable std::mutex mutex_;
	std::vector<ActionRecord> buffer_;
	size_t head_ = 0;
	size_t count_ = 0;
	uint64 nextSeq_ = 1;
};

}

#endif
