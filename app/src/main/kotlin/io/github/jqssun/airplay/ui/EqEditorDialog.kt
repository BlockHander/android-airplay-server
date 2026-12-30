package io.github.jqssun.airplay.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ElevatedCard
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import io.github.jqssun.airplay.audio.EqConfig
import io.github.jqssun.airplay.audio.EqFilter
import java.util.Locale

private val FILTER_TYPES = listOf("PK", "PK_REW", "LS", "HS", "LP", "HP", "BP", "NOTCH")
private val GAIN_FILTER_TYPES = setOf("PK", "PK_REW", "LS", "HS")

private const val MIN_FREQ_HZ = 10f
private const val MAX_FREQ_HZ = 20000f
private const val MIN_GAIN_DB = -24f
private const val MAX_GAIN_DB = 24f
private const val MIN_Q = 0.05f
private const val MAX_Q = 50f

private data class EditableEqBand(
    val id: Long,
    val filter: EqFilter,
)

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun EqEditorDialog(
    initialBands: String,
    onSave: (String) -> Unit,
    onDismiss: () -> Unit,
) {
    val nextId = remember { mutableLongStateOf(1L) }
    fun wrapFilters(filters: List<EqFilter>): List<EditableEqBand> =
        filters.take(EqConfig.MAX_FILTERS).map { filter ->
            val id = nextId.longValue
            nextId.longValue = id + 1L
            EditableEqBand(id = id, filter = filter)
        }

    var bands by remember(initialBands) { mutableStateOf(wrapFilters(EqConfig.parse(initialBands))) }
    var expandedId by remember { mutableStateOf<Long?>(null) }
    var hasValidationError by remember { mutableStateOf(false) }
    var showImportDialog by remember { mutableStateOf(false) }

    val currentSerialized = remember(bands) { EqConfig.serialize(bands.map { it.filter }) }

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false),
    ) {
        Surface(
            modifier = Modifier
                .fillMaxWidth(0.94f)
                .widthIn(max = 680.dp)
                .heightIn(max = 760.dp),
            shape = RoundedCornerShape(24.dp),
            color = MaterialTheme.colorScheme.surface,
            tonalElevation = 6.dp,
        ) {
            Column(
                modifier = Modifier.padding(20.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = "EQ Band Editor",
                            style = MaterialTheme.typography.headlineSmall,
                        )
                        Text(
                            text = EqConfig.summary(bands.map { it.filter }),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                    Text(
                        text = "${bands.size} / ${EqConfig.MAX_FILTERS}",
                        style = MaterialTheme.typography.labelLarge,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }

                // Preset chips
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    EqConfig.PRESETS.forEach { preset ->
                        val presetSerialized = remember(preset) { EqConfig.serialize(preset.filters) }
                        FilterChip(
                            selected = currentSerialized == presetSerialized,
                            onClick = {
                                bands = wrapFilters(preset.filters)
                                expandedId = null
                                hasValidationError = false
                            },
                            label = { Text(preset.name) },
                            modifier = Modifier.dpadFocus(),
                        )
                    }
                }

                // Action row
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    OutlinedButton(
                        onClick = {
                            if (bands.size < EqConfig.MAX_FILTERS) {
                                val newId = nextId.longValue
                                nextId.longValue = newId + 1L
                                val newBand = EditableEqBand(id = newId, filter = EqFilter())
                                bands = bands + newBand
                                expandedId = newId
                                hasValidationError = false
                            }
                        },
                        enabled = bands.size < EqConfig.MAX_FILTERS,
                        modifier = Modifier.dpadFocus(),
                    ) {
                        Icon(Icons.Default.Add, contentDescription = null)
                        Spacer(Modifier.widthIn(min = 6.dp))
                        Text("Add band")
                    }
                    OutlinedButton(
                        onClick = { showImportDialog = true },
                        modifier = Modifier.dpadFocus(),
                    ) {
                        Text("Import REW")
                    }
                    TextButton(
                        onClick = {
                            bands = emptyList()
                            expandedId = null
                            hasValidationError = false
                        },
                        enabled = bands.isNotEmpty(),
                        modifier = Modifier.dpadFocus(),
                    ) {
                        Text("Clear")
                    }
                }

                HorizontalDivider()

                if (bands.isEmpty()) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .weight(1f, fill = false)
                            .padding(vertical = 28.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Text(
                            text = "No EQ bands configured",
                            style = MaterialTheme.typography.titleMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                        Text(
                            text = "Choose a preset, add a band, or import REW filters.",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                } else {
                    LazyColumn(
                        modifier = Modifier
                            .fillMaxWidth()
                            .weight(1f, fill = false),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        itemsIndexed(
                            items = bands,
                            key = { _, item -> item.id },
                        ) { index, item ->
                            val isExpanded = expandedId == item.id
                            EqBandCard(
                                index = index,
                                filter = item.filter,
                                expanded = isExpanded,
                                onToggleExpanded = {
                                    expandedId = if (isExpanded) null else item.id
                                    hasValidationError = false
                                },
                                onUpdate = { updated ->
                                    bands = bands.map {
                                        if (it.id == item.id) it.copy(filter = updated) else it
                                    }
                                },
                                onDelete = {
                                    bands = bands.filterNot { it.id == item.id }
                                    if (expandedId == item.id) {
                                        expandedId = null
                                        hasValidationError = false
                                    }
                                },
                                onValidationChanged = { invalid ->
                                    if (isExpanded) {
                                        hasValidationError = invalid
                                    }
                                },
                            )
                        }
                    }
                }

                HorizontalDivider()

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.End,
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    TextButton(
                        onClick = onDismiss,
                        modifier = Modifier.dpadFocus(),
                    ) {
                        Text("Cancel")
                    }
                    Spacer(Modifier.widthIn(min = 8.dp))
                    Button(
                        onClick = { onSave(EqConfig.serialize(bands.map { it.filter })) },
                        enabled = !hasValidationError,
                        modifier = Modifier.dpadFocus(),
                    ) {
                        Text("Save")
                    }
                }
            }
        }
    }

    if (showImportDialog) {
        RewImportDialog(
            onImport = { parsed ->
                bands = wrapFilters(parsed)
                expandedId = null
                hasValidationError = false
                showImportDialog = false
            },
            onDismiss = { showImportDialog = false },
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun EqBandCard(
    index: Int,
    filter: EqFilter,
    expanded: Boolean,
    onToggleExpanded: () -> Unit,
    onUpdate: (EqFilter) -> Unit,
    onDelete: () -> Unit,
    onValidationChanged: (Boolean) -> Unit,
) {
    var freqText by remember(expanded) { mutableStateOf(formatNumber(filter.frequencyHz)) }
    var gainText by remember(expanded) { mutableStateOf(formatNumber(filter.gainDb)) }
    var qText by remember(expanded) { mutableStateOf(formatNumber(filter.q)) }

    val freqParsed = freqText.toFloatOrNull()
    val freqError = freqParsed == null || !freqParsed.isFinite() || freqParsed !in MIN_FREQ_HZ..MAX_FREQ_HZ

    val usesGain = filter.type.uppercase() in GAIN_FILTER_TYPES
    val gainParsed = gainText.toFloatOrNull()
    val gainError = usesGain && (gainParsed == null || !gainParsed.isFinite() || gainParsed !in MIN_GAIN_DB..MAX_GAIN_DB)

    val qParsed = qText.toFloatOrNull()
    val qError = qParsed == null || !qParsed.isFinite() || qParsed !in MIN_Q..MAX_Q

    val anyError = expanded && (freqError || gainError || qError)

    ElevatedCard(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(16.dp),
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .dpadFocus(RoundedCornerShape(16.dp))
                    .clickable(onClick = onToggleExpanded)
                    .padding(horizontal = 12.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Switch(
                    checked = filter.enabled,
                    onCheckedChange = { onUpdate(filter.copy(enabled = it)) },
                    modifier = Modifier.dpadFocus(),
                )
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = "Band ${index + 1}",
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Text(
                        text = formatBandSummary(filter),
                        style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.Medium),
                        color = if (filter.enabled) {
                            MaterialTheme.colorScheme.onSurface
                        } else {
                            MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f)
                        },
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                Icon(
                    imageVector = if (expanded) Icons.Default.ExpandLess else Icons.Default.ExpandMore,
                    contentDescription = if (expanded) "Collapse band" else "Expand band",
                    tint = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            AnimatedVisibility(visible = expanded) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(start = 12.dp, end = 12.dp, bottom = 12.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    HorizontalDivider()
                    Text(
                        text = "Filter type",
                        style = MaterialTheme.typography.labelMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalArrangement = Arrangement.spacedBy(4.dp),
                    ) {
                        FILTER_TYPES.forEach { type ->
                            FilterChip(
                                selected = filter.type.equals(type, ignoreCase = true),
                                onClick = {
                                    val updated = filter.copy(type = type)
                                    onUpdate(updated)
                                    val nextUsesGain = type in GAIN_FILTER_TYPES
                                    val nextGainInvalid = nextUsesGain &&
                                        (gainParsed == null || !gainParsed.isFinite() || gainParsed !in MIN_GAIN_DB..MAX_GAIN_DB)
                                    onValidationChanged(freqError || nextGainInvalid || qError)
                                },
                                label = { Text(type) },
                                modifier = Modifier.dpadFocus(),
                            )
                        }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        OutlinedTextField(
                            value = freqText,
                            onValueChange = { raw ->
                                freqText = raw
                                val parsed = raw.toFloatOrNull()
                                val invalid = parsed == null || !parsed.isFinite() || parsed !in MIN_FREQ_HZ..MAX_FREQ_HZ
                                if (!invalid) {
                                    onUpdate(filter.copy(frequencyHz = parsed))
                                }
                                onValidationChanged(invalid || gainError || qError)
                            },
                            label = { Text("Freq (Hz)") },
                            singleLine = true,
                            isError = freqError,
                            supportingText = {
                                Text(if (freqError) "10..20000" else "Hz")
                            },
                            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                            modifier = Modifier.weight(1f),
                        )

                        OutlinedTextField(
                            value = gainText,
                            onValueChange = { raw ->
                                gainText = raw
                                val parsed = raw.toFloatOrNull()
                                val invalid = usesGain &&
                                    (parsed == null || !parsed.isFinite() || parsed !in MIN_GAIN_DB..MAX_GAIN_DB)
                                if (!invalid && parsed != null && usesGain) {
                                    onUpdate(filter.copy(gainDb = parsed))
                                }
                                onValidationChanged(freqError || invalid || qError)
                            },
                            label = { Text("Gain (dB)") },
                            enabled = usesGain,
                            singleLine = true,
                            isError = gainError,
                            supportingText = {
                                Text(
                                    when {
                                        !usesGain -> "N/A"
                                        gainError -> "-24..24"
                                        else -> "dB"
                                    }
                                )
                            },
                            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                            modifier = Modifier.weight(1f),
                        )

                        OutlinedTextField(
                            value = qText,
                            onValueChange = { raw ->
                                qText = raw
                                val parsed = raw.toFloatOrNull()
                                val invalid = parsed == null || !parsed.isFinite() || parsed !in MIN_Q..MAX_Q
                                if (!invalid) {
                                    onUpdate(filter.copy(q = parsed))
                                }
                                onValidationChanged(freqError || gainError || invalid)
                            },
                            label = { Text("Q") },
                            singleLine = true,
                            isError = qError,
                            supportingText = {
                                Text(if (qError) "0.05..50" else "Width")
                            },
                            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                            modifier = Modifier.weight(1f),
                        )
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        if (anyError) {
                            Text(
                                text = "Fix highlighted values to save",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.error,
                            )
                        } else {
                            Spacer(Modifier.height(1.dp))
                        }
                        IconButton(
                            onClick = onDelete,
                            modifier = Modifier.dpadFocus(),
                        ) {
                            Icon(
                                imageVector = Icons.Default.Delete,
                                contentDescription = "Delete band",
                                tint = MaterialTheme.colorScheme.error,
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun RewImportDialog(
    onImport: (List<EqFilter>) -> Unit,
    onDismiss: () -> Unit,
) {
    var text by remember { mutableStateOf("") }
    var errorMessage by remember { mutableStateOf<String?>(null) }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Import REW Filters") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(
                    text = "Paste Room EQ Wizard (Generic) filter lines below. Active filters replace the current bands.",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                OutlinedTextField(
                    value = text,
                    onValueChange = {
                        text = it
                        errorMessage = null
                    },
                    label = { Text("REW filter text") },
                    placeholder = { Text("Filter  1: ON  PK  Fc  63.0 Hz  Gain  -3.5 dB  Q  2.10") },
                    minLines = 5,
                    maxLines = 10,
                    isError = errorMessage != null,
                    modifier = Modifier.fillMaxWidth(),
                )
                if (errorMessage != null) {
                    Text(
                        text = errorMessage!!,
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.error,
                    )
                }
            }
        },
        dismissButton = {
            TextButton(
                onClick = onDismiss,
                modifier = Modifier.dpadFocus(),
            ) {
                Text("Cancel")
            }
        },
        confirmButton = {
            Button(
                onClick = {
                    val parsed = EqConfig.parseRewText(text)
                    if (parsed.isEmpty()) {
                        errorMessage = "No valid active REW filters found."
                    } else {
                        onImport(parsed)
                    }
                },
                modifier = Modifier.dpadFocus(),
            ) {
                Text("Import")
            }
        },
    )
}

private fun formatBandSummary(filter: EqFilter): String {
    val freq = "${formatNumber(filter.frequencyHz)} Hz"
    val q = "Q ${formatNumber(filter.q)}"
    return if (filter.type.uppercase() in GAIN_FILTER_TYPES) {
        val sign = if (filter.gainDb > 0f) "+" else ""
        val gain = "$sign${String.format(Locale.US, "%.1f", filter.gainDb)} dB"
        "${filter.type} · $freq · $gain · $q"
    } else {
        "${filter.type} · $freq · $q"
    }
}

private fun formatNumber(value: Float): String {
    val formatted = String.format(Locale.US, "%.2f", value)
    return formatted.trimEnd('0').trimEnd('.')
}
