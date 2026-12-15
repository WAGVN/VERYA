#include <verya/core/ActionHistory.h>
#include <verya/core/Time.h>
#include <sstream>

namespace verya {

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

ActionHistory::ActionHistory()
    : buffer_(DEFAULT_CAPACITY)
{
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

ActionHistory &ActionHistory::instance()
{
	static ActionHistory sInstance;
	return sInstance;
}

void ActionHistory::record(const std::string &category, const std::string &description)
{
	std::lock_guard<std::mutex> lock(mutex_);
	ActionRecord rec;
	rec.sequence = nextSeq_++;
	rec.timestampMs = Time::nowMs();
	rec.category = category;
	rec.description = description;

	buffer_[head_] = std::move(rec);
	head_ = (head_ + 1) % buffer_.size();
	if (count_ < buffer_.size())
		++count_;
}

std::vector<ActionRecord> ActionHistory::snapshot() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	std::vector<ActionRecord> result;
	result.reserve(count_);

	const size_t cap = buffer_.size();
	const size_t start = (count_ == cap) ? head_ : 0;
	for (size_t i = 0; i < count_; ++i)
	{
		result.push_back(buffer_[(start + i) % cap]);
	}
	return result;
}

std::string ActionHistory::formatReport() const
{
	const std::vector<ActionRecord> items = snapshot();
	std::ostringstream oss;
	oss << "Recent Actions (" << items.size() << "):\n";
	for (const ActionRecord &rec : items)
	{
		oss << "  #" << rec.sequence << " [" << rec.timestampMs << "ms] [" << rec.category << "] " << rec.description << "\n";
	}
	return oss.str();
}

void ActionHistory::clear()
{
	std::lock_guard<std::mutex> lock(mutex_);
	head_ = 0;
	count_ = 0;
}

}
