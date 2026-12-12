# Open issues (local)

GitHub Issues are disabled on WhiteStoneTak/ramosus; until the owner enables
them, open items are tracked here.

## STUDIO-AI-1 — AI-assisted diagnoses in Why Inspector (deferred)

- **Status:** deferred — not to be built until the owner approves (same rule as D-16 for the LLM layers).
- **What:** STUDIO_SPEC.md §5.2 — after the rule-based diagnoses (overflow, z-index, centering, unclickable, CSS not applying), problems the rules cannot decide would be explained with a language model.
- **Open questions for approval:** local model (Ollama) or a hosted API; what page data may leave the device (DOM snippets, computed styles, screenshots — none of it by default); how the user turns it on per Space or per tab; how answers are marked as guesses.
- **Until then:** the Why Inspector shows only rule-based results, and says "no rule matched" when none does.
