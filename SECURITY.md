# Security Policy

## Reporting a Vulnerability

**IMPORTANT:** Do NOT create a public GitHub issue for security vulnerabilities.

### Secure Reporting

Please email security vulnerabilities to: **security@beastware.team**

Include in your report:
- Description of the vulnerability
- Steps to reproduce (if applicable)
- Potential impact assessment
- Suggested remediation (optional)

**Response Timeline:**
- Initial acknowledgment: Within 24 hours
- Investigation: 48-72 hours
- Status update: Every 7 days
- Fix and patch: As soon as possible (typically 2-4 weeks)

## Supported Versions

| Version | Release Date | End of Life | Status |
|---------|-------------|-------------|--------|
| 4.x | 2026-12 | - | ✅ Active |
| older | | | ❌ EOL |

**Security Updates:** Only the latest version receives security updates.

## Security Best Practices

OneClickRGB implements the following security measures:

### Code Security
- ✅ Regular CodeQL static analysis
- ✅ Input validation on all user inputs
- ✅ Safe C++ practices (no buffer overflows)
- ✅ No SQL injection (no SQL used)
- ✅ No credentials in code
- ✅ No hardcoded secrets

### Dependency Security
- ✅ Weekly dependency scanning (Dependabot)
- ✅ Automatic security updates
- ✅ Minimal dependencies
- ✅ Trusted sources only

### Network Security
- ✅ No unencrypted data transmission (when applicable)
- ✅ Certificate validation
- ✅ No telemetry/tracking
- ✅ Local-first design

### Build Security
- ✅ Signed releases (when applicable)
- ✅ Reproducible builds
- ✅ CI/CD security
- ✅ No 3rd-party build processes

## Known Security Considerations

### 1. Hardware Communication
OneClickRGB directly communicates with USB devices. This requires:
- Administrator rights for the service `OneClickRGBDienst.exe`, the only part that writes to devices
- Valid USB HID permissions
- Trusted device firmware

### 2. User Permissions
- The window runs without administrator rights
- The service accepts requests only from the same computer (local pipe) and checks every field
- Installed: the service runs from `Program Files`, where programs without administrator rights cannot replace it
- Portable: the service starts with administrator rights from the folder you extracted. Programs running under your
  account can change that folder, so malware could replace the service and gain administrator rights at the next logon.
  This is the price of keeping everything in one folder; use the installer if you do not want it

### 3. Module Loading
The service loads the PawnIO modules from its own folder. Only use the modules shipped with a release.

## Security Recommendations for Users

1. **Keep Updated**: Always use the latest version
2. **Verify Downloads**: Compare the file with `SHA256SUMS.txt` of the release
3. **Review Source**: Only use official repositories
4. **Report Issues**: Use secure reporting channel above
5. **Review Code**: Open-source allows security audit

## Security Disclosure Policy

Following **Coordinated Vulnerability Disclosure (CVD)**:

1. **Mandatory Disclosure Window:** 90 days after initial report
2. **Grace Period:** Additional 30 days for exceptional cases  
3. **Public Disclosure:** Only after fix is released
4. **Credit:** Researcher credited (unless they request anonymity)

## Transparency Report

We commit to transparency regarding security:

- Monthly security updates in changelog
- Annual security audit (when resources available)
- Public vulnerability database queries
- Community feedback encouraged

---

**Last Updated:** 2026-12-27
