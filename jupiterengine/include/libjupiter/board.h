#pragma once

#include <cstdint>
#include <string>

#include "dts/manager.h"
#include "evaluation/evaluator.h"
#include "movegen/move.h"
#include "util/fenParser.h"
#ifndef __clang__
    #include "util/nullables.h"
#endif

namespace libjupiter {
    class Board {
    public:
        Board(const char *_Nullable fen) 
            : m_DTSManager{new DTSManager(fen ? fen : fen::START_POS)} {}
        ~Board() { delete m_DTSManager; }
        void SetTimeControl(float seconds, float increment) { m_DTSManager->tcSeconds = seconds; m_DTSManager->tcIncrement = increment; }
        Move Go(uint64_t moveMs) { return m_DTSManager->FindBest(moveMs); }
        void SetWeights(const EvaluatorConstants& weights) { m_DTSManager->weights = weights; }
        EvaluatorConstants GetWeights() const { return m_DTSManager->weights; }
        void GetTelemetry(std::string& result) const { m_DTSManager->TelemetryJSON(result); }
        void GetMetrics(std::string& result) const { m_DTSManager->MetricsJSON(result); }
        void MakeMove(LongAlgebraicMove lan);
        void Show(std::string& result) const;

    private:
        DTSManager *_Nonnull m_DTSManager{nullptr};
    };
}
