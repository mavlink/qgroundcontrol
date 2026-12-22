# RunsOn Runner Images

The `Runner Images` workflow builds `qgc-candidate-ubuntu24-x64-*` AMIs from the RunsOn Ubuntu 24
full image, preinstalling QGC's Debian build dependencies, desktop Qt, and a CPM source seed. RunsOn
selects the newest matching AMI in the stack's AWS account and region.

## Setup

Repository settings:

- Variable `RUNS_ON_AMI_SUBNET_ID`: public subnet for the temporary Packer instance. Setting it
  also enables the weekly rebuild.
- Variable `AWS_REGION` (optional, default `us-west-2`): must match the RunsOn stack's region.
- Secret `RUNS_ON_AMI_ROLE_ARN`: OIDC role in the stack's account with the EC2 permissions Packer
  needs to build and register an AMI, plus `ec2:CopyImage`, `ec2:CreateTags`, `ec2:DescribeImages`,
  `ec2:DescribeInstances`, `ec2:DeregisterImage`, and `ec2:DeleteSnapshot` for promotion and
  retention. Grant these before enabling the weekly schedule.

Rollout:

1. Configure the settings above.
2. Dispatch `Runner Images` from the default branch.
3. Wait for the AMI build and `Smoke Test Ubuntu 24 x64` jobs. The smoke test boots that exact AMI
   and checks Qt, core build tools, and the CPM seed.
4. Set `RUNS_ON_LINUX_BUILDER` to `linux-x64-builder-prebaked`. Unset it to return to the standard
   image.

Only a smoke-tested candidate is copied to the production `qgc-runs-on-ubuntu24-x64-*` prefix that
`.github/runs-on.yml` selects.

## Retention

Cleanup touches only account-owned images tagged `Project=qgroundcontrol` and `ManagedBy=packer`
with a QGC prefix. It keeps the newest three production images, images used by any non-terminated
instance, production images under 30 days old, and candidates under seven days old.

## Windows Warm Pool

Warm pools are organization-level RunsOn configuration:

1. Copy and review `windows-warm-pool.example.yml` in the organization's `.github-private`
   repository.
2. Once the pool exists, set `RUNS_ON_WINDOWS_POOL` to `qgc-windows-x64-builder`. Unset, workflows
   use the `windows-x64-builder` runner.

Keep the pool's image and `windows-x64-builder` family list identical to `.github/runs-on.yml`
(`windows22-full-x64` lacks MSVC and would install Build Tools in every job).

## CPM Seed

The seed at `/opt/qgc-sdk/cpm` has a manifest recording source commit, dependency fingerprint, size,
and time. The cache action copies it into an empty job cache only when the fingerprint matches;
restored caches take precedence, and otherwise CPM downloads as usual.
