import type { NextConfig } from "next";
import os from "node:os";

function getLocalDevOrigins(): string[] {
  const origins = new Set<string>(["localhost", "127.0.0.1"]);
  const nets = os.networkInterfaces();
  for (const entries of Object.values(nets)) {
    for (const entry of entries ?? []) {
      if (entry.family === "IPv4" && !entry.internal) {
        origins.add(entry.address);
      }
    }
  }
  return Array.from(origins);
}

const isGithubActions = process.env.GITHUB_ACTIONS === "true";

const nextConfig: NextConfig = {
  output: "export",
  basePath: isGithubActions ? "/Engivix" : "",
  assetPrefix: isGithubActions ? "/Engivix/" : "",
  allowedDevOrigins: getLocalDevOrigins(),
  images: {
    unoptimized: true,
  },
};

export default nextConfig;
