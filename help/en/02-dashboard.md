# Dashboard

The dashboard gathers every agent found on this computer with its version, installation date, origin, license mode and usage.

- Choose a **period** and a **measure**: total, input or output tokens, or number of sessions.
- Point at a bar to read the detailed numbers.
- Double-click an agent to open its details.
- **Export statistics** writes the usage by model as a CSV file.

## How the numbers are computed

They come from the session files that the agents keep on this computer.

- *Input* excludes the tokens read from the cache, which are counted apart.
- *Output* includes the reasoning tokens.
- *Active time* adds the time between consecutive events, without the pauses longer than five minutes.
- Subagents are included in the tokens, but not in the number of sessions.

Not every agent records its tokens. The numbers are not an invoice: only the console of the vendor is authoritative.

## Models

*Models installed on this computer* lists the name, version, installation date and size of the models of Ollama, Hugging Face and LM Studio, and of the GGUF files of `~/models`.
