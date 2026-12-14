## What changed

- Hole closed: an `iterator` and a `reverse_iterator` into the same container, passed to one function, could change the container through one while a reference from the other was still in use. Iterators of different kinds into one container are now treated as overlapping arguments.
- Lean model: the iterator exemption in the call-site rule is now modeled and proved sound.
- Coding agent skills: https://github.com/safe-c-project/safe-c-skill teaches Claude Code, Codex and other agents to compile with `safecc` / `safec++` and apply the suggested rewrites.

## Upgrading

- Passing an iterator and a reverse iterator into the same container to one function, where one of them is used to change the container, now gets an error ("an argument that overlaps a mutable reference argument is not allowed in Safe C++"). Pass the container once, or use indices.
