# Hashi, the SEN Work Navigator

<img src="images/hashi-logo.png" width="96" align="right" alt="Two Noh masks, a sorrowful and a fearful one, and an ivory one between them, joined by a link">

**HASHI** (*Hybrid Adaptation & Semantic Hyperlink Integrator*) links works of different media: a movie and the novel or the play that it is based on. The icon shows the transformation of
one work into another as the masks of the Noh theatre, one face in different roles, joined by a link. (Hashi, 橋, is also Japanese for a bridge between two sides.)

It is the navigator of the relation **Adaptation** (ontology *Creative work*; label *based on*, from the other end *adapted as*; `schema:isBasedOn`, BIBFRAME `bf:hasDerivative`, Wikidata *based on*, P144).

## How a work is found

Never by its title. A file says where else it is known in `schema:sameAs`: Akari writes the Wikidata item, the TMDB movie and the IMDb title of a movie, BERT the OpenLibrary work of a book. Hashi
reads those addresses and

1. takes the **Wikidata item** from them, or looks it up by the id of TMDB (P4947), IMDb (P345) or OpenLibrary (P648) if the file has no item; an id that finds more than one item finds none;
2. reads what the item is **based on** (P144);
3. decides what kind of work each of them is (a film is a Movie; a novel, play, short story, comic or any other written work is a Book; the classes of Wikidata are followed up to four levels of
   *subclass of*). A thing that is neither (a person, an event, a game) is left out;
4. looks for a file of that work on this computer by the same ids. If there is one, the item is a target at once; if there is not, it is a **pending item** that becomes a Book or a Movie (with its
   title and its addresses; Enrich fills in the rest) when the relation is opened as a folder or the item is chosen in a menu.

The relation is **lazy**: it is worked out once, when it is first asked for, and stored at the file (the server's lazy relations, like the citations of a paper). At the original it reads *adapted as*, for the
adaptations that are on the computer.

A file without addresses has no adaptation relation: nothing is guessed. Enrich the movie (Akari) or the book (BERT) first.

## From the command line

```sh
SenWorkNavigator <file>      # prints what the file is based on, and which of those works are files already
```

## Tests

`sh tests/run.sh` (on any machine with a C++ compiler; `JSON_INCLUDE` names the folder with `nlohmann/json.hpp`) tests the Wikidata core: the ids of addresses, the lookups, the items, the kinds.
