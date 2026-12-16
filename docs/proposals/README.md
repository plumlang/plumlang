# Proposals

A proposal is a short design document for a change that is too big, or too
hard to undo, to decide in a pull request review. It says what the change
is, why it is worth it, and what it costs. The maintainers read it, discuss
it in the open, and decide before anyone writes the implementation.

Proposals live here, in `docs/proposals/`, one Markdown file each. Accepted
proposals are the record of why Plumlang is the way it is.

## When a change needs a proposal

| Change | Needs a proposal? |
|---|---|
| New syntax, or a change to what a program means or how it is type-checked (anything in [spec.md](../spec.md) beyond fixing a mistake in the wording) | Yes |
| A new standard module, or a new public type in an existing one | Yes |
| A few new functions in an existing module, in the style it already has | No: a [library proposal](https://github.com/plumlang/plumlang/issues/new?template=stdlib_proposal.yml) issue is enough |
| A new `plum` command, or a change to what an existing command does by default | Yes |
| A new flag that adds an option and changes no default | No: an issue is enough |
| A change to `plum.toml`, `plum.lock` or the registry formats | Yes |
| A change to the public embedding API (`include/plum/`) | Yes |
| Anything that breaks a program or tool that works today, including deprecating something | Yes |
| A change to this process or to [GOVERNANCE.md](../GOVERNANCE.md) | Yes |
| A bug fix: the implementation disagrees with the spec or the docs | No |
| Performance work, refactoring, tests, docs, CI, the website | No |

When in doubt, open an issue and ask. A maintainer may ask for a proposal
for any change, or say that an issue is enough.

## How it works

1. **Start with an issue.** Use the
   [language proposal](https://github.com/plumlang/plumlang/issues/new?template=language_proposal.yml)
   or [library proposal](https://github.com/plumlang/plumlang/issues/new?template=stdlib_proposal.yml)
   form, or the [other idea](https://github.com/plumlang/plumlang/issues/new?template=feature_request.yml)
   form. Describe the problem with a real example. This finds out early
   whether the idea fits, and saves you writing a proposal that has no
   chance.
2. **Write the proposal.** Copy [0000-template.md](0000-template.md) to
   `docs/proposals/0000-short-name.md`, fill it in, and open a pull request
   that adds only that file. Link the issue. Once the pull request has a
   number, rename the file to that number, padded to four digits: pull
   request #412 becomes `0412-short-name.md`.
3. **Discussion.** Anyone may comment on the pull request. The author
   updates the proposal as the design changes, so the file always shows the
   current design. Questions that are still open go in its "Open questions"
   section.
4. **Final comment period.** When the discussion has settled, a maintainer
   comments with the intended decision (accept, reject or postpone) and
   starts a final comment period of 7 days. New problems raised in that
   time are answered before the decision.
5. **Decision.** A maintainer records the decision and the reasons in a
   comment.
   - **Accepted**: the status in the file becomes `Accepted`, and the pull
     request is merged.
   - **Rejected**: the pull request is closed. The closing comment is the
     record.
   - **Postponed**: a good idea, but not now. The pull request is closed
     with the label `postponed`, and can be reopened later.
6. **Implementation.** An accepted proposal gets a tracking issue in a
   milestone (below). The implementation is a normal pull request, with the
   spec, docs, tests and code together, as
   [CONTRIBUTING.md](../../CONTRIBUTING.md) requires. It may be written by
   anyone, not only the author. The same pull request sets the proposal's
   status to `Implemented` and names the release.

If the implementation shows that the design has to change, the change goes
back to the proposal first: a small pull request that edits the accepted
file, reviewed the same way, with a shorter final comment period at the
maintainers' discretion.

## Who decides

The maintainers decide, as [GOVERNANCE.md](../GOVERNANCE.md) says. A
proposal is accepted when a maintainer approves it after the final comment
period and no other maintainer objects. If maintainers disagree, the lead
maintainer decides. Decisions that GOVERNANCE.md reserves for the lead
maintainer (licensing, security disclosure, project status and the others
it lists) stay with the lead maintainer.

A decision weighs the change against what Plumlang is for: easy to write
first ([PREAMBLE.md](../../PREAMBLE.md)), memory-safe, small, and fast.
"Other languages have it" is a reason to look, not a reason to accept.

## Timelines

- A maintainer replies to a new proposal within 14 days, even if only to
  say when it will be looked at.
- The final comment period is 7 days.
- A proposal with no activity from its author for 60 days may be closed as
  postponed. The author can reopen it at any time.

## Milestones

An accepted proposal is not a promise of a date. When it is accepted, the
maintainers open a tracking issue and put it in a milestone:

- An addition that breaks nothing can go in the next minor milestone that
  has room.
- A change that breaks something goes in two steps: a deprecation in one
  minor release and the change in a later one, or the change waits for the
  next major release (3.0 for now).
- If no milestone fits yet, the tracking issue stays without one, and the
  proposal says "Accepted, not scheduled".

A milestone's issues, including its proposals, are what its release
contains. A proposal that misses its milestone moves to the next one; the
release does not wait for it unless the maintainers say so.

## Design notes from before this process

Some designs were written before this process, as design notes in
[docs/design/](../design/), for example
[concurrency.md](../design/concurrency.md) for isolates (#150). They count
as accepted proposals and stay where they are. New designs are written as
proposals here.

## Index

| Number | Title | Status |
|---|---|---|
| | None yet | |

Add a row when a proposal is accepted.
