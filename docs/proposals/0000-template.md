# 0000: Short title

- **Status**: Draft (Draft, Accepted, Implemented in X.Y.Z, Rejected, Postponed)
- **Author**: your GitHub name
- **Issue**: #N, where the idea was first discussed
- **Pull request**: #N, this proposal
- **Tracking issue**: #N, filled in when accepted
- **Milestone**: filled in when accepted

How to use this template: copy it to `docs/proposals/0000-short-name.md`
and replace every section. Write plainly: short sentences, real code. Cut
sections that don't apply, but say why (for example "Breaks nothing").
Delete this paragraph. The process is in [README.md](README.md).

## Summary

One paragraph. What changes, in words a user would understand.

## Motivation

What is hard, unsafe or impossible to write today? Show a real program or a
snippet, not a made-up one. Who runs into it, and how often?

## The change

Show the new code and say exactly what it does. For the language, write it
the way the spec would: the syntax, the type rules, what happens at run
time, and the errors (with the codes they would use). For a library, give
every new signature and an example of use. For the `plum` command, give
the commands, flags, output and exit codes.

```plum
# The new code
```

Cover the corner cases: empty values, `none`, very large inputs, errors,
and how it works with features that already exist.

## What it breaks

Does any program, package file or tool that works today stop working or
behave differently? If yes: what breaks, what to write instead, and how
the change will be rolled out (a deprecation warning first, or 3.0). Say
"Nothing" if nothing breaks, and why you are sure.

## Cost

- **Learning**: what a beginner has to learn, and whether it makes the
  language harder to read.
- **Implementation**: which parts change (lexer, parser, checker,
  compiler, VM, stdlib, CLI, language server, formatter, the editor
  grammars) and roughly how much.
- **Run time and memory**: does it make any program slower or bigger?
- **Safety**: can it break memory safety, or the rule that the checker
  proves every type before the program runs?

## Alternatives

Other designs you considered, and why this one is better. Include doing
nothing, and doing it as a package on Orchard instead. How do other
languages solve it?

## Open questions

What is not decided yet. Each question is answered, or explicitly left to
the implementation, before the proposal is accepted.
