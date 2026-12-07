import 'dart:io';

import 'package:flutter/material.dart';

import '../models/protocol_models.dart';
import '../state/app_state.dart';

class VideosScreen extends StatefulWidget {
  final PiMapperState state;
  const VideosScreen({super.key, required this.state});

  @override
  State<VideosScreen> createState() => _VideosScreenState();
}

class _VideosScreenState extends State<VideosScreen> {
  final TextEditingController _localPathCtrl = TextEditingController();
  final TextEditingController _remoteNameCtrl = TextEditingController();
  TranscodeProfile _selectedProfile = TranscodeProfile.hd720p30;

  @override
  void dispose() {
    _localPathCtrl.dispose();
    _remoteNameCtrl.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final st = widget.state;
    final up = st.activeUpload;

    return ListView(
      padding: const EdgeInsets.all(20),
      children: [
        Row(
          mainAxisAlignment: MainAxisAlignment.spaceBetween,
          children: [
            const Text('Biblioteca de Vídeos no Raspberry Pi',
                style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold)),
            OutlinedButton.icon(
              onPressed: st.refreshVideos,
              icon: const Icon(Icons.refresh),
              label: const Text('Atualizar'),
            ),
          ],
        ),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Enviar Vídeo (Upload Resumível + SHA-256)',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 8),
                DropdownButtonFormField<TranscodeProfile>(
                  initialValue: _selectedProfile,
                  decoration: const InputDecoration(
                    labelText: 'Perfil de Transcodificação H.264 HW (Pi 3 B+)',
                    border: OutlineInputBorder(),
                    isDense: true,
                  ),
                  items: const [
                    DropdownMenuItem(
                      value: TranscodeProfile.hd720p30,
                      child: Text('720p @ 30 fps — H.264 High 4 Mbps (Recomendado)'),
                    ),
                    DropdownMenuItem(
                      value: TranscodeProfile.fhd1080p30,
                      child: Text('1080p @ 30 fps — H.264 High 8 Mbps (1 stream)'),
                    ),
                  ],
                  onChanged: (v) {
                    if (v != null) setState(() => _selectedProfile = v);
                  },
                ),
                const SizedBox(height: 10),
                Row(
                  children: [
                    Expanded(
                      child: TextField(
                        controller: _localPathCtrl,
                        decoration: const InputDecoration(
                          labelText: 'Caminho local do arquivo (.mp4/.mkv/.mov)',
                          border: OutlineInputBorder(),
                          isDense: true,
                        ),
                      ),
                    ),
                    const SizedBox(width: 8),
                    SizedBox(
                      width: 200,
                      child: TextField(
                        controller: _remoteNameCtrl,
                        decoration: const InputDecoration(
                          labelText: 'Nome no Pi (ex.: show.mp4)',
                          border: OutlineInputBorder(),
                          isDense: true,
                        ),
                      ),
                    ),
                  ],
                ),
                const SizedBox(height: 10),
                Wrap(
                  spacing: 8,
                  children: [
                    FilledButton.icon(
                      onPressed: () {
                        final path = _localPathCtrl.text.trim();
                        if (path.isEmpty) return;
                        final file = File(path);
                        final name = _remoteNameCtrl.text.trim().isEmpty
                            ? file.uri.pathSegments.last
                            : _remoteNameCtrl.text.trim();
                        st.uploadVideoFile(file, name);
                      },
                      icon: const Icon(Icons.upload_file),
                      label: const Text('Enviar ao Pi'),
                    ),
                    if (up != null && !up.completed)
                      OutlinedButton.icon(
                        onPressed: st.cancelUpload,
                        icon: const Icon(Icons.cancel),
                        label: const Text('Cancelar'),
                      ),
                    if (up != null && up.cancelled)
                      FilledButton.tonalIcon(
                        onPressed: () {
                          final path = _localPathCtrl.text.trim();
                          if (path.isEmpty) return;
                          st.uploadVideoFile(File(path), up.filename, resume: true);
                        },
                        icon: const Icon(Icons.play_arrow),
                        label: const Text('Retomar envio'),
                      ),
                  ],
                ),
                if (up != null) ...[
                  const SizedBox(height: 12),
                  LinearProgressIndicator(value: up.fraction),
                  const SizedBox(height: 4),
                  Text(
                    '${up.filename}: ${(up.fraction * 100).toStringAsFixed(1)}% '
                    '(${(up.sentBytes / (1024 * 1024)).toStringAsFixed(1)} / '
                    '${(up.totalBytes / (1024 * 1024)).toStringAsFixed(1)} MB) '
                    '• ${up.speedMBps.toStringAsFixed(2)} MB/s',
                    style: const TextStyle(fontSize: 12, color: Colors.white70),
                  ),
                ],
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),
        Card(
          child: st.remoteVideos.isEmpty
              ? const Padding(
                  padding: EdgeInsets.all(20),
                  child: Text('Nenhum vídeo encontrado no Raspberry Pi.',
                      style: TextStyle(color: Colors.white60)),
                )
              : Column(
                  children: [
                    for (final v in st.remoteVideos)
                      ListTile(
                        leading: const Icon(Icons.movie_outlined),
                        title: Text(v.name),
                        subtitle: Text('${v.sizeMb.toStringAsFixed(2)} MB'),
                        trailing: IconButton(
                          icon: const Icon(Icons.delete_outline, color: Colors.redAccent),
                          onPressed: () => st.deleteRemoteVideo(v.name),
                        ),
                      ),
                  ],
                ),
        ),
      ],
    );
  }
}
