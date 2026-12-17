#ifndef QTNG_KCP_TUNER_BUDGET_H
#define QTNG_KCP_TUNER_BUDGET_H

#include <algorithm>
#include <cstdint>

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

inline std::uint32_t stepKcpSendBudgetBbr(std::uint32_t sendBudgetSegs, std::uint32_t targetSegs,
                                          std::uint32_t memoryCapSegs, bool appLimited, bool startupGrow,
                                          std::uint32_t minSegs = 8)
{
    const std::uint32_t cap = std::max(minSegs, memoryCapSegs);
    const std::uint32_t goal = std::min(cap, std::max(minSegs, targetSegs));

    if (appLimited) {
        return std::min(std::max(sendBudgetSegs, minSegs), cap);
    }

    if (sendBudgetSegs < goal) {
        const std::uint32_t step = startupGrow ? sendBudgetSegs : std::max(1u, (goal - sendBudgetSegs) / 8);
        sendBudgetSegs = std::min(goal, sendBudgetSegs + std::max(1u, step));
    } else if (sendBudgetSegs > goal) {
        if (!startupGrow) {
            sendBudgetSegs = goal;
        }
    }

    if (sendBudgetSegs > cap) {
        sendBudgetSegs = cap;
    }
    if (sendBudgetSegs < minSegs) {
        sendBudgetSegs = minSegs;
    }
    return sendBudgetSegs;
}

static constexpr std::uint32_t kProbeGrowNum = 5;
static constexpr std::uint32_t kProbeGrowDen = 4;

static constexpr std::uint32_t kProbeTrimNum = 9;
static constexpr std::uint32_t kProbeTrimDen = 10;

inline std::uint32_t stepKcpProbeCeiling(std::uint32_t ceiling, std::uint32_t floorSegs,
                                         std::uint32_t memoryCapSegs, bool grow, bool trim)
{
    const std::uint32_t cap = std::max(floorSegs, memoryCapSegs);

    if (ceiling == 0) {
        return std::min(floorSegs, cap);
    }

    if (trim) {
        ceiling = (ceiling * kProbeTrimNum) / kProbeTrimDen;
    } else if (grow) {
        const std::uint32_t grown = std::max(ceiling + 1, (ceiling * kProbeGrowNum) / kProbeGrowDen);
        ceiling = std::min(cap, grown);
    }

    return std::min(cap, std::max(ceiling, floorSegs));
}

QTNG_NAMESPACE_END
#endif
