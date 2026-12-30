'use strict';
// Upload a bounded screenshot checkpoint while a GitHub Actions job is running.
// Test environment contains no user accounts or personal app data.
const fs = require('node:fs');
const path = require('node:path');
const label = process.argv[2];
const files = process.argv.slice(3).filter(f => fs.existsSync(f) && fs.statSync(f).isFile());
if (!label || !/^[a-z0-9-]{1,45}$/.test(label) || files.length < 1) {
  console.error('Usage: node live-checkpoint.cjs safe-label screenshot.png [ui.xml]');
  process.exit(2);
}
if (!process.env.ACTIONS_RUNTIME_TOKEN || !process.env.ACTIONS_RESULTS_URL) {
  console.error('In-run artifact API unavailable in this job; screenshots remain in final artifact.');
  process.exit(3);
}
(async () => {
  const libroot = process.env.IPA_ARTIFACT_CLIENT_DIR;
  if (!libroot) throw Error('Artifact client path missing');
  const { DefaultArtifactClient } = require(path.join(libroot, 'node_modules', '@actions', 'artifact'));
  const client = new DefaultArtifactClient();
  const result = await client.uploadArtifact(
    `ipaengine-${process.env.GITHUB_RUN_ID}-${label}`,
    files,
    { retentionDays: 1 }
  );
  console.log(`In-run screenshot artifact id=${result.id}, files=${files.length}`);
})().catch(e => { console.error('Screenshot upload failed:', e.message); process.exit(4); });
