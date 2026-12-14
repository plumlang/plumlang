# Governance

Plumlang is an Elixpo production, maintained in the `plumlang` GitHub organisation. The lead maintainer is @Circuit-Overtime. Material scope, release, governance, and lifecycle changes require maintainer review.

Changes to the language itself go through a proposal ([docs/proposals/](proposals/README.md)) and land as a change to `docs/spec.md`. Licensing, commercial terms, repository transfer, security disclosure, publication, and project-status decisions require explicit human approval by the lead maintainer. Canonical public status is recorded at [elixpo.com](https://elixpo.com).

## Roles

- **Contributors** open issues, proposals and pull requests. Anyone can be
  one; [CONTRIBUTING.md](../CONTRIBUTING.md) says how.
- **Maintainers** review and merge pull requests, triage issues, decide
  proposals, and cut releases. They follow
  [maintaining.md](maintaining.md).
- **The lead maintainer** is a maintainer who also makes the decisions
  reserved above, settles disagreements between maintainers, and holds
  the organisation's accounts and release keys.

| Maintainer | Role |
|---|---|
| @Circuit-Overtime | Lead maintainer |

## How decisions are made

- **Everyday changes** (fixes, docs, tests, performance, small additions):
  a maintainer reviews the pull request and merges it when CI passes.
- **Larger changes** (the language, new standard modules, the `plum`
  command, package formats, the embedding API, anything that breaks
  existing code): a proposal first, decided as
  [proposals/README.md](proposals/README.md) describes.
- **Reserved decisions** (licensing, commercial terms, repository
  transfer, security disclosure, publication, project status): the lead
  maintainer, as above.

Decisions are made in public, on the issue or pull request, with the
reasons written down. Security problems are the exception: they are handled
privately as [SECURITY.md](SECURITY.md) describes, and made public with the
fix.

## Disagreements

1. Discuss it on the issue or pull request, with examples. Most
   disagreements end here.
2. If maintainers still disagree, any of them can ask the lead maintainer
   to decide. The lead maintainer decides within 14 days and writes down
   why.
3. Conduct problems are not design disagreements. They go to the people
   in [CODE_OF_CONDUCT.md](../CODE_OF_CONDUCT.md#reporting).

## Becoming a maintainer

1. A maintainer nominates a contributor who has made good contributions
   over at least three months: merged pull requests, reviews, or help with
   issues.
2. The other maintainers have 7 days to comment. The lead maintainer
   decides.
3. The new maintainer is added to the table above, to the organisation,
   and to [`.github/CODEOWNERS`](../.github/CODEOWNERS) for the parts they
   look after.

A maintainer can step down at any time. A maintainer who has been inactive
for a year is asked whether they want to stay; if not, or with no answer
in 30 days, they become an emeritus maintainer and lose merge rights.
Emeritus maintainers can come back the same way as new maintainers.

## Releases

- A minor release (2.6, 2.7) ships when the issues in its milestone are
  done, not on a fixed date. Milestones are kept small enough to finish in
  about two months.
- A patch release (2.5.1) ships when a fix needs to reach users before the
  next minor release.
- What each kind of release may change, and which releases get fixes, is
  in the stability policy (#254). How a release is cut is in
  [releasing.md](releasing.md).
