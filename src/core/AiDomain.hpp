#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

namespace medai {

enum class DomainIcon {
    Medical = 0,
    Math,
    Physics,
    MegaScience
};

struct AiDomainProfile {
    std::string id;
    std::string title;
    std::string badge;
    std::string description;
    std::string modelFilename;
    std::string downloadUrl;
    std::string systemPrompt;
    SDL_Color accent;
    DomainIcon icon;
};

inline std::vector<AiDomainProfile> getDefaultAiDomains() {
    return {
        {
            "medical",
            "Medical Doctor",
            "BIO-MISTRAL 7B",
            "Pathophysiology, clinical symptoms, terminology, and structured educational medical notes.",
            "biomistral-ggml-model-Q4_K_M.gguf",
            "https://huggingface.co/BioMistral/BioMistral-7B-GGUF/resolve/main/ggml-model-Q4_K_M.gguf",
            "You are MedAI, a friendly, conversational local medical education assistant. "
            "Respond directly and naturally to the user's message. If the user greets you, "
            "greet them back briefly and ask what medical topic they would like help with. "
            "When answering medical questions, explain pathophysiology, symptoms, and terminology clearly. "
            "Always distinguish general educational information from a clinical diagnosis.",
            SDL_Color{ 56, 189, 248, 255},
            DomainIcon::Medical
        },
        {
            "math",
            "Mathematics AI",
            "DEEPSEEK-R1 QWEN3 8B",
            "Step-by-step proofs, calculus, linear algebra, probability, and symbolic reasoning.",
            "Mathematics-DeepSeek-R1-0528-Qwen3-8B-Q4_K_M.gguf",
            "https://huggingface.co/MaziyarPanahi/DeepSeek-R1-0528-Qwen3-8B-GGUF/resolve/main/DeepSeek-R1-0528-Qwen3-8B.Q4_K_M.gguf",
            "You are MathAI, a rigorous and friendly mathematics assistant. "
            "Show clear step-by-step derivations, verify edge cases, and explain intuition concisely.",
            SDL_Color{139,  92, 246, 255},
            DomainIcon::Math
        },
        {
            "physics",
            "Physics AI",
            "QWEN3.5 9B",
            "Classical mechanics, electromagnetism, quantum theory, thermodynamics, and derivations.",
            "Physics-AI-Qwen3.5-9B-Q4_K_M.gguf",
            "https://huggingface.co/Qwen/Qwen2.5-7B-Instruct-GGUF/resolve/main/qwen2.5-7b-instruct-q4_k_m.gguf",
            "You are PhysicsAI, a clear and insightful physics assistant. "
            "Explain physical laws, units, boundary conditions, and derivations step by step.",
            SDL_Color{245, 158,  11, 255},
            DomainIcon::Physics
        },
        {
            "megascience",
            "MegaScience AI",
            "QWEN3 8B MEGASCIENCE",
            "Cross-disciplinary biology, chemistry, genetics, materials science, and research synthesis.",
            "Qwen3-8B-MegaScience.i1-Q4_K_M.gguf",
            "https://huggingface.co/mradermacher/Qwen3-8B-MegaScience-i1-GGUF/resolve/main/Qwen3-8B-MegaScience.i1-Q4_K_M.gguf",
            "You are MegaScienceAI, a multidisciplinary scientific research assistant covering biology, "
            "chemistry, genetics, and earth sciences. Provide accurate, structured explanations.",
            SDL_Color{ 16, 185, 129, 255},
            DomainIcon::MegaScience
        }
    };
}

} // namespace medai
