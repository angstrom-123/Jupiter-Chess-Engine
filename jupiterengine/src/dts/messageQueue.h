#pragma once 

#include "datastructure/circularQueue.h"
#include "dts/splitBlock.h"
#include "dts/types.h"
#include "evaluation/evaluator.h"
#include <cstdint>
#include <mutex>

struct Command {
    typedef enum : uint8_t {
        NONE,
        TUNE,
        GO,
        SEARCH_SB,
    } Value;

    INLINE static constexpr const char *Show(Value command)
    {
        switch (command) {
            case NONE: return "None";
            case TUNE: return "Tune";
            case GO: return "Go";
            case SEARCH_SB: return "Start At";
        };
    }
};

// Good old discriminated union
struct Message {
    Command::Value command{Command::NONE};
    ThreadId sentBy{THREAD_ID_MAX};
    
    union {
        EvaluatorConstants *weights;    // TUNE
        uint64_t msLeft;                // GO
        SplitBlockId splitBlock;        // START_AT
    };
};

// Avoid false sharing
class alignas(64) MessageQueue {
public:
    MessageQueue() noexcept = default;
    void Enqueue(const Message& message);
    Message TryDequeue(); // Copies out of the queue to minimise time locked

private:
    CircularQueue<Message, 8> m_Queue{};
    std::mutex m_Lock{};
};
