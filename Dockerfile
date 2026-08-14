# syntax=docker/dockerfile:1
FROM ubuntu:24.04 AS build

ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates cmake g++ ninja-build \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
COPY . .
RUN cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --parallel \
    && ctest --test-dir build --output-on-failure

FROM ubuntu:24.04 AS runtime
RUN useradd --create-home --uid 10001 edgefleet
WORKDIR /opt/edgefleet
COPY --from=build /workspace/build/edgefleet /usr/local/bin/edgefleet
COPY scenarios ./scenarios
RUN mkdir -p artifacts && chown -R edgefleet:edgefleet /opt/edgefleet
USER edgefleet
ENTRYPOINT ["edgefleet"]
CMD ["--help"]
