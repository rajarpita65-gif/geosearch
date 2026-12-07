#!/bin/bash
# Two-pass build: pass 1 lays out the document, page numbers of headings are read from the PDF, pass 2 writes the TOC.
set -e
cd "$(dirname "$0")"
python3 build_report.py > /dev/null
soffice --headless --convert-to pdf GeoSearch_Report.docx >/dev/null 2>&1
python3 find_pages.py
python3 build_report.py pass2
soffice --headless --convert-to pdf GeoSearch_Report.docx >/dev/null 2>&1
python3 find_pages.py check
