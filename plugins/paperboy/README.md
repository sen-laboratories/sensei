<!--
SPDX-License-Identifier: MIT
SPDX-FileCopyrightText: 2026 SEN Labs e.U.
-->
<p align="center">
  <img src="images/paperboy-logo.jpg" alt="Paperboy: an open book whose text turns into a graph" width="320" />
</p>

<h1 align="center">SEN Paperboy</h1>

Finds out what a scientific paper is, fetches its metadata and tells you where it can be read for free. For PDF and EPUB files, with the features

| Feature | What it does | Network |
|---|---|---|
| **identify** | A DOI that the document states (a field of the file, the first page, an arXiv stamp) says "paper": sets the semantic type `META:TYPE` = `document/scientific-paper` | no |
| **enrich** | Looks the paper up in [OpenAlex](https://openalex.org) and [Unpaywall](https://unpaywall.org) and writes title, authors with ORCID and affiliation, date, keywords, venue, the open access status and links, the number of citations and the cited works into the attributes of the file, and the abstract into a file of its own (see *The abstract*) | yes |
| **extract** | The papers that this one cites, as references (outgoing relations); a cited paper that is on this computer is told by its path. **Off for the server for now** (see below), `SenPaperboy --extract` works | only if not enriched |

```sh
SenPaperboy --identify paper.pdf          # is it a paper? (sets the semantic type)
SenPaperboy --enrich --email me@example.org *.pdf    # look up and write the attributes
SenPaperboy --extract --local paper.pdf   # cited papers that are on this computer
SenPaperboy --move-abstracts *.pdf        # abstracts of an earlier version into files of their own
```
The server calls the plugin with the file (`B_REFS_RECEIVED` with `SEN:self` for the extraction, `'SEer'` for enrich, `'SEid'` for identify). **Tracker's Enrich** sends `B_REFS_RECEIVED` *without* `SEN:self` and with `wipe` (Shift held): that is an enrichment, and the work is announced by a notification ("Enriching paper") which the answer replaces ("Paper enriched (OpenAlex)", naming where it was found, with what was found; or why nothing was). `SenPaperboy --help` lists the options, `--facts` shows what is read from a document.

**Why the feature flag `extract` is off.** The server asks every plugin with this flag for the *contained* relations of a file and uses the first one that it finds for a file type; the signature of Paperboy sorts before that of the PDF extractor, so with both installed the bookmarks of PDFs would disappear from the menus. The citations are outgoing relations, which the server does not ask extractors for yet. When it does, set `SEN:plugin:extract` to 1 in `Resources.rdef`.

## How the DOI is found

In this order, the first that OpenAlex knows wins:

1. `dc:identifier` of the file (from an earlier run, or by a person)
2. the fields of the document that hold a DOI: Subject, Keywords, `doi`, `DOI`, `WPS-ARTICLEDOI`, ...
3. the text of the **first page**; an arXiv stamp (`arXiv:1706.03762v5`) gives the DOI that DataCite registers for it, `10.48550/arxiv.1706.03762`
4. a DOI on the following pages (the first 3 pages are read, `max_pages`): only the first two, they are most likely cited papers, and *identify* does not take them as a sign of a paper; *enrich* takes one only if the first page has the title of the work that it names
5. the **title** (the Title field of the document if it looks like a title, else the biggest text of the first page) searched in OpenAlex; a hit is taken only if its title is at least 85 % the same words
   Several hits can be this like the title: they are rated (how like the title, then the rank of OpenAlex, then that a year is known) and shown in the window of SEN for choices, the best first, with where each comes from (the registrant of its DOI: arXiv, Zenodo, bioRxiv, a publisher...). Cancel, and nothing is written. `--auto` (or *Ask which one if several are found* off in the settings of SEN) takes the best without asking, which is what a batch of files wants.

### The other sources

A paper that OpenAlex does not know (a workshop paper of this year, a preprint of the last days) is asked for in three more sources, none of which needs a key or a login. A paper that they find is a paper like any other: it gets the semantic type, the metadata they have, and the file is named after the title.

6. **arXiv**, by the identifier that the document names (the stamp of the first page), asked for at once: that is the paper. Its DOI is the one of the journal if the authors gave one, else the one of DataCite; the PDF is the open access copy (`green`).
7. by the **title** (the same rules as for OpenAlex: at least 85 % the same words, several hits are chosen from), one source after the other, the first with a match wins:
   **Semantic Scholar** (abstract, authors, venue, citation count, open access PDF), **DBLP** (the computer science bibliography: authors, venue, year, DOI and the edition) and **arXiv** (the preprints).

What they say is in the attribute `paperboy:state` (`service`). They do not give the cited works (only OpenAlex does). A source that does not answer is skipped, and the next is asked: Semantic Scholar shares a small pool among all clients without a key and answers *429* when it is used up, and DBLP can put a page for bots in front of its interface (a page that no program can answer: Paperboy does not try to pass it). Both are noted in the log, and switched off with the settings below.

If no service knows the paper (a new demo paper, a report), the title of the **document** itself becomes `dc:title` (the status in `paperboy:state` is `title_from_document`) and the file is named after it: papers come with names like `paper354.pdf`. Nothing else is guessed. A document without a usable title is left alone and the notification says so.

The text comes from MuPDF (PDF and EPUB; a book is laid out first). A file that needs a password is not read.

## What is written

The attributes are the same for all formats and use the vocabularies that exist (Dublin Core, schema.org), `SEN:` where there is none. **Bibliographic data fills what is missing** (what a person or another program has put into a file stays, `--overwrite` or `overwrite = yes` replaces it); **the data of access is refreshed on every run**.

| Attribute | Type | Content (source) |
|---|---|---|
| `dc:identifier` | string | the DOI, bare and lower case: `10.1038/nature14539` (another kind of identifier that is there stays) |
| `dc:title`, `dc:type` | string | title; the kind of work (`article`, `preprint`, `book-chapter`, ...) |
| `dc:creator` | string | the names of the authors, a list separated by `,` (a name that has a comma is in quotes: `"Hunt, Andy",Dave Thomas`; programs that know the list, like Shoji, show the names one by one) |
| `schema:author` | message | one `schema:author` entry per author: `schema:name`, `schema:identifier` (ORCID URL), `schema:affiliation` |
| `dc:date` | time | day of publication |
| `dc:subject` | string | the topics and keywords, a list separated by `,`: the **topics** of the classification (the OpenAlex `topics`, the best three; the categories of arXiv by their names, `cs.CL` is *Computation and Language*), then the **keywords** (OpenAlex `keywords` with a score of 0.3 or more; if there are none the `concepts`). See *Topics and labels* |
| `dc:publisher`, `dc:language`, `dcterms:isPartOf` | string | publisher, language, journal / conference / repository |
| `schema:url` | string | the page about the paper (*Source*): that of the DOI, else the abstract at arXiv, else a landing page that is not the PDF, else the page at OpenAlex |
| `schema:contentUrl` | string | direct link to a PDF (*Full text*): that of the best open access copy, else of another copy (the published one first, then the accepted, then the submitted), else the PDF at arXiv; only if there is one |
| `SEN:oaStatus` | string | `gold`, `green`, `hybrid`, `bronze`, `diamond` or `closed` |
| `schema:encoding` | message | one `schema:MediaObject` per place to read the paper (best first): `schema:contentUrl`, `schema:encodingFormat`, `SEN:source` (`unpaywall` or `openalex`), `SEN:oaStatus`, `SEN:version`, `schema:license`, `SEN:isBest` |
| `SEN:citationCount` | int32 | how often the paper is cited |
| `paperboy:state` | message | what the plugin found out: `status` (`ok`, `doi_not_found`, `not_in_openalex`), `checked`, `doiSource`, `openAlexId`, `unpaywall`, and a `reference` message per cited work (`id`, `doi`, `title`, `year`; up to 500), so that the extraction needs no network |
| `Media:Thumbnail` | raw | the title page (first page of the PDF or EPUB) as a PNG, for the icon views of the file manager and readable when enlarged. Its longer side is 320, 640 or 800 pixels (`thumbnail_size`: small, medium, large; large is the default). It is the first page only; Shoji shows a paper of several pages with sheets under it, drawn from the page count; for the bookmark of a web publication the first screen of its page, which its Reference takes over (drawn by [PlutoBook](https://github.com/plutoprint/plutobook), which runs no JavaScript: a page that only a script fills gets none; made in the background after the bookmark is saved); one that is there stays (`thumbnail`, `--thumbnail` makes it by hand, also for a bookmark or a Reference) |
| `schema:numberOfPages` | int32 | the number of pages of a PDF (not of an EPUB, whose pages depend on the layout); Shoji shows it under the thumbnail ("12 pages"); the Reference of the work gets the number of its publication; one that is there stays unless `overwrite` |
| `META:TYPE` | string | `document/scientific-paper` (with the Haiku type `BEOS:TYPE` made sure first) |

The attributes live in BFS: they are lost when the file is copied to another file system. `dc:identifier` is indexed on the volume of an enriched file (needed to find cited papers on this computer); packagefs cannot be indexed.

The type `document/scientific-paper` and the attribute info of these attributes (public names, the columns that Tracker offers, the `dc:identifier` index on every volume) come from the ontology package **`sen_ontology_papers`** of [sen-oni](https://github.com/sen-laboratories/sen-oni), which this plugin requires: `pkgman install sen_plugin_paperboy` brings it along. The attributes that hold a message (`schema:author`, `schema:encoding`, `paperboy:state`) have no column, Tracker cannot show a message. Tracker takes the columns from the Haiku type (`BEOS:TYPE`), which stays `application/pdf`: the semantic type `META:TYPE` is what SEN works with.

## The authors

The authors of an enriched paper become **people**: files of the type `entity/x-vnd.sen-labs.entity.person` (in the Library, else next to the paper), named after the author, with the *Authorship* relation to the work (its Reference, see below) and to the paper itself, a publication of the work (made by the SEN server, like BERT does for the authors of a book). OpenAlex gives the name and, for many authors, the **ORCID iD**. An author with an iD is looked up, by the iD (nobody is guessed from a name):

| Where | What | Into |
|---|---|---|
| [ORCID](https://orcid.org) (public API) | name, **biography** (written by the person), homepage, the current employment | `foaf:name`, `foaf:givenName`, `foaf:familyName`, `dc:description`, `foaf:homepage`, `schema:jobTitle` |
| [Wikidata](https://www.wikidata.org) (the entry with that ORCID iD, for notable people) | the **photo**, the birth date, the homepage and a short description if ORCID has none, the Wikipedia page | `Media:Thumbnail` (the photo, as the cover is for a book), `schema:birthDate`, `schema:sameAs` |
| [Wikimedia Commons](https://commons.wikimedia.org) | the license and the photographer of the photo, and its page | `schema:license`, `schema:creditText`, `schema:image` |

`schema:sameAs` lists the iDs of the person (ORCID, Wikidata, Wikipedia): a person is found again by the ORCID iD, on any volume (the Library can be on another one than the paper), and not made twice; one without an iD is found by the name in the folder of the paper. What a person has written stays unless you overwrite (Shift on Enrich). An author without an ORCID iD is a person with the name alone.

The setting `authors` says which authors: `all` (the default, the first ones: *Max. number of entities to extract* in the settings of SEN, 10 by default), `orcid` (only those with an iD) or `no`. The photos are somebody else's work: their license and photographer are in the attributes, so that an application that shows the photo can say who made it.

## Topics and labels

What a paper says about its subject becomes **classification entities** (the setting `topics`, on): the terms of its **classification** (the OpenAlex topics, the arXiv categories) become **Topic** entities (`classification/x-vnd.sen-labs.entity.topic`), its **keywords** become **Label** entities (`classification/x-vnd.sen-labs.entity.label`). A keyword that is also a topic (as letters) is the topic only. The paper (the file) and, if it has one, its Reference are **associated** with each of them (the relation *Association*, as a label that the user puts on a file), so that the menu of SEN shows the files and works with a topic or label, and a query for a topic finds the papers on it.

The entities are made in the **current context** (a context is a namespace: the same topic can mean something else in another one, a Legal, a Medical or a Technical term, and the default context, which is every file, is not cluttered with them; it also says where they came from). One that exists in that context is found again (the name is compared in any case, `Deep Learning` is `deep learning`) and not made twice; nothing is written into it. A `/` in a term becomes `-` (a file name cannot hold a path), a name is at most 120 bytes. The most of each kind is *Max. number of entities to extract* (10). Without the SEN server the terms are in `dc:subject` only, and the next enrichment makes the entities.

### The institutions of the authors

The institutions that the paper names for an author become **institutions** (`entity/x-vnd.sen-labs.entity.institution`, in the Library like the people), and the person is *affiliated with* each of them (the *Affiliation* relation, stored at the person). Two sources say something different, and the plan joins them by the ROR iD (`core/PaperAffiliations.cpp`):

- **The paper** (OpenAlex) names the institutions of the author **at the time of the paper**, with the ROR iD, the country and the type, but with no dates and no role.
- **ORCID** lists the employments that the person keeps, with the **dates, the role and the department**, and names the institution by an id of a register, a ROR iD where it can.

So an institution of the paper that ORCID has an employment at gets that employment's *Since*, *Until*, *Role* (`SEN:REL:Role`) and *Note* (the department); two positions at one institution are two affiliations. An institution of the paper that ORCID does not know is affiliated without dates. A current employment (no end date) at an institution that the paper does not name is added: it is where the person is now. So is an employment that covers the day the paper was published, though it is over now (a recent paper often has no institutions at OpenAlex: ORCID then says where the author was). A past employment elsewhere is left out: a career would make a file of every institution that a person ever worked at. A date is as exact as the person gave it (`2019` is since 1 January 2019, until 31 December 2019).

Only an institution **with a ROR iD** is made: nobody is guessed from a name The institutions that the paper names, and those where an author held a position when the paper was published (ORCID dates), are also the ones that the **paper comes from**: the paper gets the relation *Source Institution* (*produced at*, `schema:sourceOrganization`, in the papers ontology) to each of them, once however many authors share the institution. The relation is stored at the paper only: an institution does not list its papers (thousands of them), they are found from the institution as *produced*. The employer that only ORCID knows is one of them only if the employment covers the day of the paper (a current job that began after the paper is not). (an affiliation that arXiv gives as a line of text stays what it is, the `schema:affiliation` of the author in `schema:author`). The file has the name, `dc:identifier` (the bare ROR iD), the country, the city (ORCID has it) and the type, and the link to the registry in `schema:sameAs`. An institution is found by its ROR iD on any volume (the paper's first), so one that the **SEN Campus** plugin enriched is not made twice, and what a file has is never overwritten: Enrich the institution to get its names, the parent organization, the topics and the counts. The setting `affiliations` switches this off.


### How sure the relations are

Every relation that Paperboy makes (Authorship, Affiliation, Source Institution) carries a **confidence** (`SEN:REL:Confidence`, 0 to 1, read as a percentage or a probability; an estimate, not a measurement). It is made of the evidence for the relation (the weights are in sento's `SenConfidence.h`, the table in `core/PaperConfidence.h`):

- **Authorship:** 0.97 if the person was found by the ORCID iD that the paper gives for the author; 0.90 if the person was made from the paper's entry; 0.50 if a file of the same name was there already and nothing else is known (it may be another person of that name).
- **Affiliation:** 0.90 if ORCID lists the employment or the paper names the institution; 0.99 if both do.
- **Source Institution:** the institution that the paper names for an author is 0.90; an employment that has a start and an end and covers the day of the paper 0.75; one that began before it and goes on 0.55; one without dates 0.35. An author with two positions on that day gives each of them less (the paper may come from either: 0.75 becomes 0.53). The authors who are at the same institution add up, but the authors of one paper repeat each other, so each further one counts half: four authors with a current position give 0.83 where one gives 0.55.

A relation that has no value was made or confirmed by a person and counts as 1; making a relation again with a higher estimate raises the value, and nothing Paperboy does lowers it or changes a confirmed one.

(Wikimedia sends a header with an empty value, which is valid HTTP but which Haiku's HTTP client wrongly refuses, so Wikimedia is read over a socket, `common/SocketHttp.h`; the other services go through the client of Haiku.)

## Citations

Paperboy is the application of the relation **Citation** (`relation/x-vnd.sen-labs.relation.citation`, CiTO `cites`), which the server works out **lazily**: the first time the citations of a paper are asked for (*Open related*), the server asks Paperboy once (`sensei::cmd::kResolve`) and stores the answer at the paper, so that later asks read it. What the plugin does:

1. **Reads the document, locally.** MuPDF gives the text of every page; `core/PaperReferences` finds the reference list (a heading like References, Bibliography, Literaturverzeichnis), splits it into entries (numbered `[1]` / `1.`, labelled `[ADG+16]` as in the alpha style, or author-year: IEEE, Vancouver, APA, Harvard, Chicago, ACM, ACL with the names given name first and one to a line), reads the authors, year, title, DOI and arXiv id of each, and finds the places in the text that cite them (`[3]`, `[BCFL13]`, `[4]-[6]`, `(Vaswani et al., 2017)`, `Smith (2010a)`, `{Subramahmian, p46ff}`), with the **pinpoint** that a place gives into the cited work: `p. 46`, `p46ff` (open ended), `pp. 45-67`, `S. 12 f.`, `Sec. 3.2`, `Chapter 2`. A place that does not match exactly one entry is left out. Journal page numbers are those of the cited work, not of a PDF of it. The words of scholarly citing (`core/PaperNomenclature`, English, German and Latin) are no names and no titles: `et al.` in its forms (also `et alii`, `and 6 other authors`, `and co-workers`, `u. a.`), the signals `cf.`, `see also`, `vgl.` (`See` stays an author), `n.d.` and `in press` where the year would be, and in the list `ibid.`, `idem` and `op. cit.`, which are filled from the entry that they point to.
2. **Resolves locally.** A cited work that is a file on this computer (a Reference or a paper, found by `dc:identifier` or `SEN:arxivId`, on all volumes, not in the Trash) is a target at once; an entry that gives neither (the list of an ACL paper names the Transformer by title and year only) is found by its **title** (setting `title_match`: the same words in any case, a year that is the same or one off, the first author's family name among the authors of the file; a Reference is taken before a file, and two different works that fit equally are no answer); each place that cites it with a pinpoint of its own is a set of properties of the relation (places with the same pinpoint, or none, are one; `SEN:REL:marker`, `SEN:REL:year`, `schema:pageStart`, `schema:pageEnd`, `SEN:REL:section`).
3. **Hands over the rest as pending items.** Any other cited work is an item with a key (`doi:...`, `arxiv:...`, else `ref:` and a hash of the entry) and a name; the server keeps it as a pending item (compact, not yet an entity). When the relation is opened as a folder, or one item from the menu, the server asks Paperboy again (`sensei::cmd::kMaterialise`) and each item becomes a **Reference** (`entity/x-vnd.sen-labs.entity.reference`) with what the list says (title, authors, year, DOI, arXiv id, the entry as `dcterms:bibliographicCitation`, and as the Source (`schema:url`) the web address that the entry prints or that a link of the PDF puts on it; see *Works on the web*) in the Library folder of the current context; a work that has a file by then is not made again.
4. **Intents from Semantic Scholar** (setting `intents`): one request (`/paper/{id}/references`, no key; the paper is asked by its DOI or arXiv id) gives for each cited work why it is cited and whether it counts as influential. The intents become CiTO terms (`SEN:REL:Intent`: *background* is `cito:obtainsBackgroundFrom`, *methodology* `cito:usesMethodIn`, *result* `cito:usesConclusionsFrom`) and `SEN:REL:influential`, on every place of the work; they are matched to the cited works by DOI, arXiv id or an unambiguous title. Semantic Scholar has intents only for part of the papers (a recent one has none): then the citations are plain. A service that does not answer leaves them out and nothing else changes.
5. **OpenAlex only as a fallback**: if the document has no reference list that can be read (a scan), the cited works of OpenAlex (`referenced_works`, what an enrich stored, else asked) are the items, with the DOI or the OpenAlex id as the key.

**The paper is enriched, too.** When the server asked for the citations of a paper that was never looked up (no `paperboy:state`), Paperboy enriches it after its answer, with the notifications of an enrichment. That is the same as *Enrich*, with the same settings: the file is renamed after its title if `rename` is on, what it has is replaced only with `overwrite`, and with several papers of the title you are asked which one (`choose`). It starts when the server has finished the request for the citations, and an open citations folder finds the renamed file by its SEN:ID. Not with `local_only`.

`SenPaperboy --citations <file>` prints the items that the server would get (no server needed; no network unless the fallback runs).

The older **extraction** (`--extract`, the items of the first versions: label, path, DOI, title, year) is still there; the extract feature of the plugin is off.
Items of the extraction have an entry for each cited work in each field (the format of the server): `_label` (title, else DOI), `path` (the file on this computer that has the cited DOI as `dc:identifier`, else `https://doi.org/<doi>`), `doi`, `title`, `year`; the fields are mapped to `SEN:TO:PATH`, `dc:identifier`, `dc:title` and `SEN:REL:year`. A paper has no contained relations: a request for them (`--self`) is answered with nothing.
The papers that cite this one are not stored (only their number); relations are the business of the server, the plugin writes none.

## The work: the Reference of a paper

A paper (the file) is one **publication** of a work; the work itself is a **Reference** (`entity/x-vnd.sen-labs.entity.reference`, the `fabio:Work` of the papers ontology). The PDF, the preprint, an EPUB are files that are published as the same Reference. With the setting `reference` (on) an enrichment does this after the metadata is written:

1. **Finds the Reference** of the paper by its DOI, else its arXiv id, else its OpenAlex id (`dc:identifier`, `SEN:arxivId`, `SEN:openAlexId` are indexed): another paper may have made it from its reference list, or the preprint was enriched before. If there is none it is **made** in the Library of the current context, named after the title.
2. **Writes the work into it**: the same bibliographic and access data as into the file (what is there stays, `overwrite` replaces it), and the ids. The Reference has no `paperboy:state`: it is the result, not a file that was enriched. The thumbnail of the paper is the one of its Reference, if that has none (or with `overwrite`).
3. **Relates the file to it** (the relation **Publication**, `schema:exampleOfWork`, both directions, written by the server) with the **stage of the version** where the sources say it: an arXiv paper, or one of the type *preprint*, is a preprint; otherwise the stage is left empty (nothing is guessed).
4. **Relates the authors to the work first** (Authorship), and to the file too, which is one of its publications, so that the way from the PDF to its authors stays one step. **Moves the Source Institution** of the paper to the Reference: the institutions that the authors' positions say the paper comes from are related to the Reference, and a relation that an earlier enrichment made at the file is taken away.

The **citations of a Reference** are read from the files that publish it: the server asks Paperboy (the same lazy relation), and Paperboy finds the PDF or EPUB with the same DOI or arXiv id (a query, not a question to the server, which waits for the answer) and reads its reference list. A Reference without a file on this computer has the citations that OpenAlex lists, if it has a DOI.

**Enriching a Reference** (Enrich on the entity, for example one that was made from a citation) looks the work up: by its DOI, else its arXiv id, else (when it has no id) its citation text or title and authors are sent to **Crossref** (`query.bibliographic`). A work counts only if it is the same one: the title is nearly the same (85 %), the year is the same or one off (a preprint and the published paper) and the first author's family name is one of the authors. Two that fit equally well are no answer. The data of the work is then written into the Reference as above. Nothing is changed if no source knows the work for sure; a Reference with no year in it can hardly be matched by Crossref (the same title is often registered more than once).

### Retractions, corrections and new versions

With the setting `check_updates` (on) an enrichment also asks **Crossref** about the DOI of the paper (`updated-by`, with the findings of **Retraction Watch**; `update-to` for a paper that is itself a notice), and takes what OpenAlex says of a retraction. The notification says it first (*This work was retracted (2010-02-06).*), and the state is kept in `bibo:status` of the file and of its Reference: `retracted`, `expression of concern`, `superseded` or `corrected` (the worst of what is known; it is only raised). Each notice becomes a Reference of its own with a relation to the work: **Retraction** (retracts / retracted by), **Revision** (updates / updated by, with what the publisher calls the notice) or **Supersession** (supersedes / superseded by), with the date of the notice. Nothing is deleted. What is named after a retracted work is called **<title> (retracted)**: its Reference, and the paper if Paperboy renames papers. The title itself (`dc:title`) carries no mark, also not the publisher's (*RETRACTED:*): `bibo:status` says it. The Reference of a retraction notice is named after the work without *Retraction:*, as the relation says that; its title stays as published. DOIs of arXiv and Zenodo are not registered at Crossref and are not asked about. To check a paper again, enrich it again.

**Cited works.** When the citations of a paper are worked out, OpenAlex is asked which of the cited DOIs are of retracted works (one request for 50 of them). Such a citation is shown as **<title> (retracted)** in the menu, and a file or Reference of the work gets `bibo:status`, also the Reference that is made when the citation is opened. The notification of an enrichment says how many of the cited works that OpenAlex lists are retracted.

### Works on the web

Essays, posts and reports of labs are cited more and more, and no index knows most of them. For these Paperboy keeps and reads the address:

* **From the citing document:** the address that an entry of the reference list prints, and the link that the PDF puts on the words of an entry (a link to doi.org or arXiv gives the DOI or the arXiv id). Tracking parameters and fragments are removed. An address that was cut at the end of a line is not taken.
* **From a web search**, if you switch one on (below): *Enrich* on a Reference that has no Source and that no index knows searches for the page, and so does a double click on its citation.
* **From you**, as the last resort: a Reference that has no Source offers *Find source* in Shoji, which searches the web for the title and the author in the web browser. Enter the address of the page as Source.
* **Enrich** on a Reference whose Source is a web page (and which no index knows) reads that page: the title, authors, publisher, date, language and description that it declares (JSON-LD, the `citation_*` and Dublin Core tags, Open Graph, else its title). Only what the Reference lacks is written, so the citation wins over the page; the description becomes the abstract. A page whose title is not that of the Reference is not taken, and a DOI on the page leads to the normal look-up. The page is asked without your e-mail address; with `local_only` no page is read.
* **The page of an article.** Journals describe each article in the tags that indexes of papers read (Highwire; OJS, [Open Research Europe](https://ore.eu) and most publishers). Besides the above, Paperboy takes the **abstract** (`citation_abstract`), the **PDF** (`citation_pdf_url`, kept as the full text, so a double click on a citation can fetch it) and the **reference list** (`citation_reference`, as lines or as fields). The list gives the citations of a work whose document is not here and whose references OpenAlex does not know.
* **A DOI that no index knows** (a work of the last weeks): *Enrich* reads the page that `doi.org` leads to, and takes it if it names the same DOI.

#### The web search

Two providers can be asked. Each is off until you switch it on in the settings (`context_dev`, `marginalia`; with both off nothing is searched); the *Get key…* button opens the page where its key is made.

| Provider | Key | Good to know |
| --- | --- | --- |
| [Context.dev](https://www.context.dev) | optional (free account); without one the allowance is smaller | general web search. Its [terms](https://www.context.dev/terms) allow it to keep searches and results and to train with them (zero data retention has to be granted to your organisation by them) |
| [Marginalia](https://about.marginalia-search.com/article/api/) | required: free by e-mail for non-commercial use; `public` is a shared key that is often used up | small and independent sites; big company blogs are often not in it |

What is sent is the title and the family name of the first author, without your e-mail address. A hit counts only if it has the cited title (with or without the name of its site); a hit that is a DOI or on arXiv is looked up as a paper. The other pages are read, at most five. A single page that names the author is taken. If there are several, they are ordered by whether they name the author and by when the [Wayback Machine](https://web.archive.org) first copied them (an original is copied before what is written about it; only the addresses of the hits are sent to it), and you are asked which one it is. With *ask which one* off in the settings that all plugins share, the first that names the author is taken. The notification says which provider found the page.

### The abstract

Neither a paper file nor a Reference holds the abstract as an attribute: it is a **Markdown file** beside it, named after it (`<name>.md`, without `.pdf` or `.epub`; the abstract in a further language is `<name>.<language>.md`), and linked to it by the relation **Description** (`relation/x-vnd.sen-labs.relation.description`, *describes* / *described by*) with the *Kind* `abstract` (`SEN:REL:Kind`) and the language of the text (`dc:language`). A paper file and its Reference share one such file. So a work can have its abstract in several languages, and the text is yours to edit: what a file has stays unless you overwrite. A file of that name that is somebody's own (not the description of this work, with other text) is not touched: the abstract goes to `<name>.abstract.md` then. The text is rebuilt from the inverted index of OpenAlex, or comes from arXiv or Crossref.

A work that still has the abstract in `dc:description` (made by an earlier version) hands it over to such a file at its next enrichment, or at once, without the network, with `SenPaperboy --move-abstracts <files>`. The attribute is removed when the file says the same text; without the SEN server it is left as it is.

### Opening a citation

A double click on a citation (or its item in the menu of the relation) opens the cited work where the citation names it:

* The target is a **Reference**: Paperboy looks for the files that publish it (the same DOI or arXiv id, on any volume) and takes the best one to read: one that is not a preprint (its type is not *preprint* and its DOI is not one of arXiv) before a preprint, else the first. The file opens in its viewer at the **page of the cited work** that the citation gives (`schema:pageStart`, a printed page number such as `p. 46`): the page labels of the PDF turn it into a page of the file (`46` is the page that is labelled 46), a file without labels is taken as numbered from 1, and a page that the file does not have opens the file at its start. The viewer is told by the navigator for places in documents (Toji gets the place as a Web Annotation target, BePDF the page number).
* A Reference **without a file** on this computer gets one: the work is looked up as an enrichment of the Reference does (OpenAlex, Unpaywall), without an id also by its title, and the
  first open access location that answers with a PDF is **downloaded** into `Publications` of the Library of the current context, after asking (setting `download`). The question has **More information…**, which opens the page of the paper (its abstract) in the web browser while the question stays, above the other windows, to be answered afterwards. *Remember decision* keeps the answer as that setting: *Download* as `always`, *Cancel* as `never`; closing the window (Escape) is no decision. The file gets the metadata and the thumbnail, is related
  to the Reference (Publication) and opens at the page. A notification says what was fetched from where. The hosts of the copies are not told your e-mail address.
* **Without a download** (`download = never`) only the links are kept with the Reference (*Source*: the page of the paper, *Full text*: the copy), and the page opens in the web browser. *Cancel* in the question keeps the links and opens nothing.
* A work **without a DOI or arXiv id** and without a free copy is read **on the web**: its Source opens in the web browser. Without a Source the web is searched for it, if a search is
  switched on (see *Works on the web*), and what was found is kept in the Reference.
* A Reference with no free copy and no page, or any other target, opens as a double click on it would: the Reference in Shoji.

On the command line `SenPaperboy --open [--page N] <file>` does the same for a Reference or the file of a citation.

## Settings

A plugin has no window of its own: the settings are shown by the **Settings window of SEN** (Deskbar menu, *Settings…*, under *Plugins*), which asks the plugin for them and gives it back what you change; the plugin keeps them in `~/config/settings/sen/paperboy.settings`, lines of `key = value` (`#` starts a comment), which you can also edit by hand (comments and unknown lines stay when the window changes a value). The command line and the environment (`SEN_PAPERBOY_EMAIL`) win over the file.

| Key | Default | |
|---|---|---|
| `email` | your own contact | Your address for the "polite pool": OpenAlex gets it as `mailto` and in the user agent, and **Unpaywall requires it**. Empty: the address of your own contact, from the field *Myself* of the settings of SEN (node *Plugins*): `Name <address>`, or the name of a person whose contact has the address. Without any only OpenAlex is asked, which has the open access data of Unpaywall, too. The hosts that a cited paper is downloaded from are not told the address |
| `unpaywall` | yes | ask Unpaywall for the open access status and the locations |
| `rename` | yes | rename the file after `rename_pattern` once it is enriched: the names of papers say nothing |
| `rename_pattern` | `{title}` | tokens `{year}` `{first_author}` `{title}` `{doi}`: `{title}` gives `Deep learning.pdf`, `{year}_{first_author}_{title}` gives `2015_LeCun_Deep learning.pdf` |
| `rename_underscores` | no | blanks in the new name become `_` (`Deep_learning.pdf`) |
| `overwrite` | no | replace title, authors, ... that the file already has (Tracker: Shift on Enrich) |
| `api_key` | - | your free key of OpenAlex ([openalex.org/settings/api](https://openalex.org/settings/api)). Without one all requests from your address share a small daily budget that can be used up (the notification then says so) |
| `context_dev`, `marginalia` | no | search the web for cited essays and posts with this provider (see *Works on the web*) |
| `context_dev_key`, `marginalia_key` | empty | their keys: optional for Context.dev, required for Marginalia |
| `title_search` | yes | look a paper up by its title if there is no DOI |
| `semantic_scholar`, `dblp`, `arxiv` | yes | ask this source for a paper that OpenAlex does not know (`arxiv = no` also stops the look-up of an arXiv identifier of the document) |
| `authors` | all | make people of the authors of an enriched paper: `all`, `orcid` (only those with an ORCID iD) or `no` |
| `affiliations` | yes | make institutions of the affiliations of the authors (those with a ROR iD) and affiliate the person with them |
| `reference` | yes | make the Reference (the work) of an enriched paper and relate the file to it as a publication; the institutions of the paper go to the Reference |
| `check_updates` | yes | ask Crossref about retractions, corrections and new versions of an enriched paper (see *Retractions, corrections and new versions*) |
| `title_match` | yes | a cited work with no DOI and no arXiv id is the file on this computer with the same title, a year that is the same or one off and the same first author (a Reference before a file; two different works that fit are no answer) |
| `topics` | yes | make Topic and Label entities of the classification and the keywords of an enriched paper and associate the paper and its Reference with them |
| `intents` | yes | the citations of a paper get the intents and the influence that Semantic Scholar says (one request, no key) |
| `thumbnail` | yes | the title page becomes the thumbnail of the file, the page of a web publication that of its bookmark and Reference (an existing thumbnail stays, unless `overwrite`) |
| `thumbnail_size` | large | `small` (320 px), `medium` (640 px) or `large` (800 px): the longer side of the thumbnail; made again with `overwrite` or `--thumbnail` |
| `max_pages` | 3 | pages from the start that are searched for a DOI |
| `local_only` | no | extraction: only cited papers that are on this computer |
| `download` | ask | the free copy of a cited paper that is opened: `ask` first, `always` download, or `never` (only keep the link). `SEN_PAPERBOY_DOWNLOAD` sets it for one run |

`choose` (ask which one if several are found) and the most entities that are made (the first authors of a long list) are not set here: they are the same for all plugins and are set once in the Settings window of SEN, under **Plugins** (*Ask which one if several are found*, *Max. number of entities to extract*). An older `choose` or `max_authors` line in the file is ignored; `--auto` takes the best for one run.


**Privacy.** What leaves the computer: the DOI, and your address if you gave one; for the authors the ORCID iDs. The title search sends the title (at most 250 characters) of the document, to OpenAlex and, if it does not know the paper, to the other sources: switch it off with `title_search = no`, or a source with its own setting. Nothing else of the document is sent. The requests are paced (about 6 a second, a "slow down" is waited out) and sequential: a batch of files is worked one by one.

## Build and test

On Haiku (needs `mupdf1.28_devel`, `spdlog_devel`, `nlohmann_json`):

```sh
./build.sh -j4            # bin/SenPaperboy, with the attributes of the plugin
../../package.sh paperboy # sen_plugin_paperboy-<version>.hpkg
```
`core/` has the logic that needs no Haiku (DOI scanner, readers of the answers, abstract, names, settings, the reference list and in-text citations of a paper with their pinpoints (`PaperReferences.h`: numbered and author-year styles, a citation that does not match exactly one entry is left out); standard C++ and nlohmann/json), tested on any machine with `tests/run.sh` (set `JSON_INCLUDE` to the folder that has `nlohmann/`). `tests/plugin-client.sh` builds a client that talks to the installed plugin like the server does.

The end-to-end tests with the real SEN server are in `sen-core/tests/vm/PaperboyCitationTest.cpp` (started by `paperboy-citations.sh`): the citations of a PDF and what the server stores, References made when the relation is opened as a folder, and the Reference of an enriched paper. The last one needs the network and three free papers of arXiv that cite each other (the Transformer 1706.03762, BERT 1810.04805 and GPT-3 2005.14165, in `/Develop/test/citations/arxiv`; the PDFs are not part of the source tree): they are enriched one after the other, each makes its Reference once, and the list of BERT (the Transformer by title and year only, no id) and the one of GPT-3 (labels such as `[DCLT18]`; BERT by its arXiv id, the Transformer by title) lead to the Reference that is there already, never to a second one.

| File | |
|---|---|
| `App.cpp` | the application: command line, requests of the server, settings |
| `Paperboy.cpp` | identify, enrich, extract: how the pieces fit |
| `PaperText.cpp` | text and fields of the first pages, the title page as a picture, the page that a printed page number is (MuPDF) |
| `PaperWebPicture.cpp` | the first screen of a web page as a picture (PlutoBook, built by `packaging/plutobook`) |
| `PaperHttp.cpp` | the polite HTTP client |
| `PaperStore.cpp` | reading and writing attributes, finding cited papers on this computer |
| `PaperWork.cpp` | the Reference of a paper, the Publication relation, opening a cited work at its place |
| `core/` | everything else |

## Differences from the first specification

[`docs/spec.md`](docs/spec.md) is the specification this started from. It was written without SEN's conventions, so:

* **Attributes, not `xattr` keys:** `sen.schema:name` is `dc:title`, `sen.dcterms:identifier` is `dc:identifier`, `sen.schema:datePublished` is `dc:date` (a time), `sen.schema:keywords` is `dc:subject`, `sen.schema:abstract` is a Description file of the paper and its Reference, `sen.pdf_url` is `schema:contentUrl`, `sen.oa_status` is `SEN:oaStatus`, `sen.schema:type` is the semantic type `META:TYPE`, `sen.status` is in `paperboy:state`. Structured values are messages (`schema:author`, `schema:encoding`), not JSON strings.
* **Relations are the server's.** The plugin does not write `SEN:relation`; the extraction returns the citations in the format of the plugins. `dcterms:isReferencedBy` is only the count.
* **Two plugins in one:** the "Enricher" (Unpaywall) and the "Extractor" (OpenAlex) are the features *enrich* and *extract* of one plugin; OpenAlex also supplies the bibliographic data and the open access data when Unpaywall cannot be asked (no address) or does not know the DOI (arXiv).
* **Keywords** come from the OpenAlex `keywords` (the `concepts` are deprecated and only the fallback); the OpenAlex `topics` and the arXiv categories are the topics. Both are in `dc:subject`, and both become entities (*Topics and labels*).
* **DOI search** uses MuPDF (no GROBID or PDFMiner), the fields of the document and the arXiv stamp, and looks first on the first page. The title search uses `search=` (ranked) and checks the hit instead of taking the first.
* **Renaming** is on, after the title (`{title}`): legal and tidy (`/` becomes `-`, `:` becomes ` - `, `\ * ? " < > |` go, at most 100 bytes, cut at a word); a name that exists gets ` 2`, ` 3`, ... The pattern of the specification is `rename_pattern = {year}_{first_author}_{title}` with `rename_underscores = yes`.

## Licenses

The source is MIT. The plugin is linked to MuPDF (AGPL), so the package is under the terms of the AGPL, too (`NOTICE-mupdf` in its documentation). The data of OpenAlex and Unpaywall is open (CC0).
