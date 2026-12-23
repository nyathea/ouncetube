# All that build.sh needs: devkitPro, the Switch 2 devkit, and Node for TizenTube.
FROM docker.io/devkitpro/devkita64:20260219
RUN apt-get update && \
    apt-get install -y --no-install-recommends build-essential ca-certificates curl git nodejs npm python3 && \
    rm -rf /var/lib/apt/lists/*
# Checks the packages' signing key itself.
RUN curl -fsSL https://raw.githubusercontent.com/ouncebrew/ounce-devkit/5e957599bd498643d82e5470aec80da67a12685d/install.sh -o /tmp/install.sh && \
    sh /tmp/install.sh && rm /tmp/install.sh
