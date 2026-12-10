# Wiki pages

These files are the [GitHub wiki](https://github.com/EmaadAkhter/nexify-solar/wiki). When
anything in this folder changes on `main`, the [Wiki workflow](../../.github/workflows/wiki.yml)
copies it to the wiki. To start it by hand, go to Actions → Wiki → Run workflow.

- One file per page. The file name is the page name, with `-` for spaces
  (`How-it-works.md` is the page "How it works").
- Link between pages with `[[Page name]]`. Link to code with full GitHub URLs.
- `_Sidebar.md` is the menu on every page.
- This README is not copied.
- Edits made on the wiki website are overwritten by the next publish, so make them here.
