# The place for shared matches (../receiver.py). Build it from the folder above: docker build -f server/Dockerfile -t zhdefinitive-matches:local .
FROM python:3.12-alpine
WORKDIR /app
COPY zhm.py receiver.py maps.txt ./
RUN adduser -D -H -u 10001 matches && mkdir /matches && chown 10001:10001 /matches && chmod 700 /matches
USER 10001:10001
ENV PYTHONDONTWRITEBYTECODE=1
CMD ["python", "-I", "-c", "import sys; sys.path.insert(0, '/app'); import receiver; receiver.Server('/matches', 8080).serve_forever()"]
