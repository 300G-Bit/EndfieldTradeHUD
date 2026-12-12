#pragma once
#include "engine/paper_engine.h"

namespace Trade::Ai
{
    void Initialize(SArena* permanentArena, EngineState* eng);
    void Shutdown();

    // Runs AI analysis for the active instrument + active ledger (uses configured OpenAI / Gemini HTTP API,
    // or deterministic multi-factor Quant Tactical Engine when offline / automated / LocalQuantOnly).
    void RequestAnalysis(EngineState* eng, const SChar* userPrompt);

    // Populates local quant tactical cards immediately (also called on startup so cards are ready).
    void RunLocalQuantAnalysis(EngineState* eng, const SChar* customNote = nullptr);

    bool IsRequestInFlight();
} // namespace Trade::Ai
