# SEN Habibi

<img src="images/habibi-logo.svg" alt="The Habibi logo: an open book with the nodes of a graph" width="128" align="right">

**Habibi**: **HA**rvesting **BIB**liographic **I**nformation.

Reads BibTeX bibliographies (`.bib`), so that a collection of references that you already have becomes part of your files.

- **A `.bib` file lists its works.** Open the SEN menu of the file, *Open contained*: the works are listed with title, authors and year ("All for One and One for All (Nelson 1987)").
  A long bibliography is grouped by where the works appeared (the conference of a year, the journal), else by year.
- **A work becomes a Reference when you open it**, drag it out or add it to the Library: a file of the type Reference with title, authors, DOI, arXiv id, link and the entry as
  its citation. A work that is a Reference on your computer already (the same DOI or arXiv id) is found again, not made twice.
- **From there it is a Reference like any other:** enrich it (Paperboy looks it up, fetches the paper if you want), follow its citations, read it. Its relation *listed in* leads
  back to the bibliography (in the ontology: Composition of the kind *lists*, `dcterms:references`).

Nothing is looked up on the internet just by reading a bibliography, and the `.bib` file is not changed.

## What is read

All entry types, `@string` abbreviations and `#`, values in braces or quotes, names as `Family, Given` or `Given Family` (with `and`, `and others`, organisations in braces), the
usual LaTeX accents and signs, DOI and arXiv id from the fields where they are usually found. A broken entry is skipped, the rest of the file is read. Files up to 32 MB.

## Command line

```
SenHabibi file.bib              # the works, as the SEN server gets them
SenHabibi --identify file.bib   # set the semantic type (document/bibliography)
```

## Tests

`sh tests/run.sh` builds and runs the tests of the parser (`core/`, plain C++, also on other systems).
