FROM node:22-bookworm-slim AS frontend-build

WORKDIR /app/frontend
COPY frontend/package*.json ./
RUN npm ci --legacy-peer-deps
COPY frontend/ ./
RUN npm run build

FROM gcc:13-bookworm AS engine-build

WORKDIR /app
COPY engine/ ./engine/
RUN make -B -C engine lib

FROM python:3.11-slim

WORKDIR /app

COPY backend/requirements.txt ./backend/requirements.txt
RUN pip install --no-cache-dir -r backend/requirements.txt

COPY backend/ ./backend/
COPY data/ ./data/
COPY report/GeoSearch_Report.pdf report/GeoSearch_Report.docx ./report/
COPY --from=engine-build /app/engine/build/libgeosearch.so ./engine/build/libgeosearch.so
COPY --from=frontend-build /app/frontend/dist/ ./frontend/dist/

EXPOSE 10000
CMD ["sh", "-c", "uvicorn app.main:app --app-dir /app/backend --host 0.0.0.0 --port ${PORT:-10000}"]
