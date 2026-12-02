# SPDX-License-Identifier: LGPL-2.1-or-later
# Produces a derived build tree. Never writes to the pinned reference tree.
[CmdletBinding()]
param(
    [string]$ReferenceDirectory = (Join-Path $PSScriptRoot '..\..\reference\haiku'),
    [Parameter(Mandatory = $true)][string]$DestinationDirectory
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$reference = [IO.Path]::GetFullPath($ReferenceDirectory).TrimEnd('\')
$destination = [IO.Path]::GetFullPath($DestinationDirectory).TrimEnd('\')
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).TrimEnd('\')
$allowedBuild = $projectRoot + '\build\'
$allowedTest = $projectRoot + '\tests\hardware\'
if (!$destination.StartsWith($allowedBuild, [StringComparison]::OrdinalIgnoreCase) -and
    !$destination.StartsWith($allowedTest, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Destination must be a derived subdirectory of this project build or tests/hardware.'
}
if ($destination.StartsWith($reference + '\', [StringComparison]::OrdinalIgnoreCase) -or
    $destination.Equals($reference, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Refusing to overwrite the pinned reference.'
}
$provenance = Get-Content -LiteralPath (Join-Path $reference 'PROVENANCE.json') -Raw | ConvertFrom-Json
if ($provenance.commit -ne 'c74fbe2f662010fd3731f14d8fcd306ba0ffe78c') {
    throw 'Unreviewed upstream commit. Rebase the source patches explicitly.'
}
$sourceFiles = @($provenance.files | Where-Object { $_.path.StartsWith('generic/') })
# Validate every file before copying any file.
foreach ($file in $sourceFiles) {
    $path = Join-Path $reference $file.path
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ine $file.sha256) {
        throw "Reference checksum mismatch: $($file.path)"
    }
}
foreach ($file in $sourceFiles) {
    $target = Join-Path $destination $file.path.Substring('generic/'.Length)
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
    [IO.File]::Copy((Join-Path $reference $file.path), $target, $true)
}
$script:edits = [Collections.Generic.List[object]]::new()
function Edit-Exact([string]$File, [string]$Old, [string]$New, [string]$Reason, [int]$ExpectedMatches = 1) {
    $path = Join-Path $destination $File
    $text = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
    $oldText = $Old.Replace("`r`n", "`n")
    $newText = $New.Replace("`r`n", "`n")
    $matches = 0
    $offset = 0
    while (($offset = $text.IndexOf($oldText, $offset, [StringComparison]::Ordinal)) -ge 0) {
        ++$matches
        $offset += $oldText.Length
    }
    if ($matches -ne $ExpectedMatches) {
        throw "Patch anchor must match $ExpectedMatches times (found $matches): $File ($Reason)"
    }
    [IO.File]::WriteAllText($path, $text.Replace($oldText, $newText), [Text.UTF8Encoding]::new($false))
    $script:edits.Add([pscustomobject]@{ file = $File; reason = $Reason; matches = $matches })
}

Edit-Exact 'CDspCommObject.cpp' @'
	strcpy( m_szCardName, "??????" );
'@ @'
	// Windows port: constructor failure leaves explicit, destructible state.
	m_pDspCommPage = NULL;
	m_pDspCommPageBlock = NULL;
	m_dwCommPagePhys = 0;
	m_pwDspCodeToLoad = NULL;
	strcpy( m_szCardName, "??????" );
'@ 'Initialize communication-page ownership before allocation'

Edit-Exact 'CDspCommObject.cpp' @'
	pOsSupport->GetPageBlockPhysSegment(m_pDspCommPageBlock,
													0,
													PhysAddr,
													dwSegmentSize);
	m_dwCommPagePhys = PhysAddr;
'@ @'
	Status = pOsSupport->GetPageBlockPhysSegment(m_pDspCommPageBlock,
		0, PhysAddr, dwSegmentSize);
	if (NULL == m_pDspCommPage || ECHOSTATUS_OK != Status ||
		dwSegmentSize < COMM_PAGE_PHYS_BYTES)
	{
		pOsSupport->FreePhysPageBlock(COMM_PAGE_PHYS_BYTES, m_pDspCommPageBlock);
		m_pDspCommPageBlock = NULL;
		m_pDspCommPage = NULL;
		return;
	}
	m_dwCommPagePhys = PhysAddr;
'@ 'Propagate common-buffer address query failure without using an invalid DMA address'

Edit-Exact 'CDspCommObject.cpp' "`tGoComatose();" @'
	// Surprise removal must not touch the unmapped/inaccessible PCI BAR.
	if (m_pOsSupport->IsHardwareAccessible() && NULL != m_pDspCommPage)
		GoComatose();
'@ 'Guard final DSP MMIO after surprise removal or allocation failure'

Edit-Exact 'C3gDco.cpp' @'
) : CDspCommObject( pdwRegBase, pOsSupport )
{
'@ @'
) : CDspCommObject( pdwRegBase, pOsSupport )
{
	// Base construction can fail when its DMA common buffer cannot be allocated.
	if (NULL == m_pDspCommPage)
		return;
'@ 'Prevent dereferencing a missing communication page in derived construction'

Edit-Exact 'C3g.cpp' "`tGetDspCommObject()->LoadFirmware();" @'
	Status = GetDspCommObject()->LoadFirmware();
	if (ECHOSTATUS_OK != Status)
		return Status;
'@ 'Return firmware or allocation error before querying an uninitialized card'

Edit-Exact 'CDspCommObject.cpp' @'
ECHOSTATUS CDspCommObject::LoadFirmware()
{
'@ @'
ECHOSTATUS CDspCommObject::LoadFirmware()
{
	// Firmware includes long sleeps and is forbidden in ISR/DPC context.
	if (KeGetCurrentIrql() != PASSIVE_LEVEL || !m_pOsSupport->IsHardwareAccessible())
		return ECHOSTATUS_OPERATION_CANCELED;
'@ 'Enforce firmware initialization IRQL and PnP lifetime contract'

Edit-Exact 'CDaffyDuck.cpp' @'
	pOsSupport->GetPageBlockPhysSegment(pPageBlock,
													0,
													PhysAddr,
													dwSegmentSize);

	pDuck->m_dwDuckEntriesPhys = PhysAddr;
'@ @'
	Status = pOsSupport->GetPageBlockPhysSegment(pPageBlock,
		0, PhysAddr, dwSegmentSize);
	if (ECHOSTATUS_OK != Status || NULL == pDuck->m_DuckEntries ||
		dwSegmentSize < PAGE_SIZE)
	{
		delete pDuck;
		return NULL;
	}
	pDuck->m_dwDuckEntriesPhys = PhysAddr;
'@ 'Validate descriptor-page VA and entire logical segment before exposing the ring'

Edit-Exact 'CEchoGals_transport.cpp' "`tReset( wPipeIndex );" @'
	Status = Reset( wPipeIndex );
	if (ECHOSTATUS_OK != Status)
		return Status;
'@ 'Propagate open/close reset failure and retain descriptor pages when reset fails' 2

Edit-Exact 'CDspCommObject.cpp' "`t`tSendVector( DSP_VC_START_TRANSFER );" @'
		ECHOSTATUS commandStatus = SendVector(DSP_VC_START_TRANSFER);
		if (ECHOSTATUS_OK != commandStatus)
			return commandStatus;
		if (!WaitForHandshake())
			return ECHOSTATUS_DSP_TIMEOUT;
'@ 'Propagate start command failure and wait for DSP acknowledgement'

Edit-Exact 'CDspCommObject.cpp' "`t`tSendVector( DSP_VC_STOP_TRANSFER );" @'
		ECHOSTATUS commandStatus = SendVector(DSP_VC_STOP_TRANSFER);
		if (ECHOSTATUS_OK != commandStatus)
			return commandStatus;
		// A queued vector is insufficient to release DMA-accessible memory.
		if (!WaitForHandshake())
			return ECHOSTATUS_DSP_TIMEOUT;
'@ 'Stop and reset must acknowledge completion before releasing DMA buffers' 2

$modified = @($script:edits.file | Sort-Object -Unique | ForEach-Object {
    $path = Join-Path $destination $_
    [pscustomobject]@{ file = $_; sha256 = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
})
$manifest = [ordered]@{
    upstream_commit = $provenance.commit
    source_directory = $reference
    generated_utc = [DateTime]::UtcNow.ToString('o')
    patches = $script:edits.ToArray()
    modified_files = $modified
    note = 'Derived Windows build copy; reference files and original copyright/license notices preserved.'
}
$manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $destination 'WINDOWS-PATCHES.json') -Encoding utf8
Write-Output "Verified and copied $($sourceFiles.Count) source files; applied $($script:edits.Count) bounded Windows patches to $($modified.Count) files."
