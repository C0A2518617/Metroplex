# Coding style

- Prefer clear, narrow interfaces over speculative frameworks.
- Use RAII for ownership and make ownership visible in types.
- Prefer `const`, immutable inputs, and contiguous containers where practical.
- Keep platform headers at platform/backend boundaries.
- Avoid hidden mutable global state; pass context explicitly when state matters.
- Treat allocations in hot loops as a performance bug until measured otherwise.
- Comments explain why a non-obvious choice exists, not what the syntax already says.

Naming uses `PascalCase` for types, `snake_case` for functions and variables, `UPPER_SNAKE_CASE` only for compile-time configuration macros, and one primary type per header where practical. Error paths must preserve the operation that failed; HRESULTs are checked immediately.
