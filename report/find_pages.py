import json, subprocess, sys, re
heads = json.load(open("/tmp/heads.json"))
n = int(re.search(r"Pages:\s+(\d+)", subprocess.run(["pdfinfo", "GeoSearch_Report.pdf"], capture_output=True, text=True).stdout).group(1))
pg = [subprocess.run(["pdftotext", "-f", str(i), "-l", str(i), "-layout", "GeoSearch_Report.pdf", "-"], capture_output=True, text=True).stdout for i in range(1, n + 1)]
body0 = next(i for i, t in enumerate(pg) if "CHAPTER 1" in t)          # first body page (0-based)
pages, miss = {}, []
for lvl, text, key in heads:
    found = None
    for i in range(body0, n):
        lines = [l.strip() for l in pg[i].splitlines()]
        if lvl == 1 and key.startswith("CHAPTER"): ok = key in lines
        elif lvl == 1: ok = any(l.startswith(key) and "..." not in l for l in lines)
        else: ok = text in lines
        if ok: found = i - body0 + 1; break
    if found is None: miss.append(text)
    pages[key] = str(found if found else 0)
json.dump(pages, open("/tmp/toc_pages.json", "w"))
print("pdf pages:", n, "body starts at pdf page", body0 + 1, "| missing:", miss)
if len(sys.argv) > 1:
    toc = [i for i, t in enumerate(pg) if "Table of Contents" in t]; ab = [i for i, t in enumerate(pg) if t.strip().startswith("Abstract") or "\nAbstract" in t[:200]]
    print("abstract pdf pages:", [i + 1 for i in ab][:3], "TOC pdf pages:", [i + 1 for i in toc][:3])
