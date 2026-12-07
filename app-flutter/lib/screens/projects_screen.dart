import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../state/app_state.dart';

class ProjectsScreen extends StatefulWidget {
  final PiMapperState state;
  const ProjectsScreen({super.key, required this.state});

  @override
  State<ProjectsScreen> createState() => _ProjectsScreenState();
}

class _ProjectsScreenState extends State<ProjectsScreen> {
  final TextEditingController _nameCtrl = TextEditingController(text: 'palco_principal');
  final TextEditingController _jsonCtrl = TextEditingController();

  @override
  void dispose() {
    _nameCtrl.dispose();
    _jsonCtrl.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final st = widget.state;

    return ListView(
      padding: const EdgeInsets.all(20),
      children: [
        const Text('Projetos de Mapeamento (Local e Pi)',
            style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold)),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Row(
              children: [
                Expanded(
                  child: TextField(
                    controller: _nameCtrl,
                    decoration: const InputDecoration(
                      labelText: 'Nome do projeto',
                      border: OutlineInputBorder(),
                      isDense: true,
                    ),
                  ),
                ),
                const SizedBox(width: 8),
                FilledButton.icon(
                  onPressed: () => st.saveProjectOnPi(_nameCtrl.text.trim()),
                  icon: const Icon(Icons.save),
                  label: const Text('Salvar no Pi'),
                ),
                const SizedBox(width: 8),
                OutlinedButton.icon(
                  onPressed: () {
                    final jsonStr = st.project.toPrettyJson();
                    _jsonCtrl.text = jsonStr;
                    Clipboard.setData(ClipboardData(text: jsonStr));
                    ScaffoldMessenger.of(context).showSnackBar(
                      const SnackBar(content: Text('JSON do projeto copiado para a área de transferência')),
                    );
                  },
                  icon: const Icon(Icons.copy),
                  label: const Text('Exportar JSON'),
                ),
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Importar / Editar JSON do Projeto',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 8),
                TextField(
                  controller: _jsonCtrl,
                  maxLines: 6,
                  style: const TextStyle(fontFamily: 'monospace', fontSize: 12),
                  decoration: const InputDecoration(
                    hintText: 'Cole aqui um projeto JSON exportado...',
                    border: OutlineInputBorder(),
                  ),
                ),
                const SizedBox(height: 8),
                FilledButton.tonalIcon(
                  onPressed: () {
                    final ok = st.importProjectJson(_jsonCtrl.text);
                    ScaffoldMessenger.of(context).showSnackBar(
                      SnackBar(
                        content: Text(ok ? 'Projeto importado com sucesso!' : (st.lastError ?? 'Erro')),
                      ),
                    );
                  },
                  icon: const Icon(Icons.file_upload),
                  label: const Text('Importar JSON'),
                ),
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),
        Card(
          child: st.remoteProjects.isEmpty
              ? const Padding(
                  padding: EdgeInsets.all(16),
                  child: Text('Nenhum projeto listado no Raspberry Pi.',
                      style: TextStyle(color: Colors.white60)),
                )
              : Column(
                  children: [
                    for (final p in st.remoteProjects)
                      ListTile(
                        leading: const Icon(Icons.layers_outlined),
                        title: Text(p.name),
                        trailing: FilledButton.tonal(
                          onPressed: () =>
                              st.loadProjectFromPi(p.name.replaceAll('.json', '')),
                          child: const Text('Carregar'),
                        ),
                      ),
                  ],
                ),
        ),
      ],
    );
  }
}
