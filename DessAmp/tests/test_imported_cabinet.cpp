#include "../ImportedCabinet.h"
#include "../CabinetFolder.h"

#include <cassert>
#include <iostream>

namespace fs = std::filesystem;
namespace cabinet = dessamp::cabinet;

void WriteWav(const fs::path& path, const std::int16_t sample)
{
  // One 48 kHz mono PCM16 frame.
  const std::uint8_t wav[] = {
    'R','I','F','F',38,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
    1,0,1,0,0x80,0xbb,0,0,0,0x77,1,0,2,0,16,0,'d','a','t','a',2,0,0,0,
    static_cast<std::uint8_t>(sample), static_cast<std::uint8_t>(static_cast<std::uint16_t>(sample) >> 8)
  };
  std::ofstream output(path, std::ios::binary);
  output.write(reinterpret_cast<const char*>(wav), sizeof(wav));
  output.close();
  assert(output);
}

float ReadSample(const std::string& reference, const fs::path& library)
{
  std::vector<float> audio;
  double rate = 0.0;
  assert(dsp::wav::Load(cabinet::Resolve(reference, library).c_str(), audio, rate) == dsp::wav::LoadReturnCode::SUCCESS);
  assert(rate == 48000.0 && audio.size() == 1);
  return audio[0];
}

template <typename Action>
void ExpectFailure(Action action)
{
  try { action(); }
  catch (const std::exception&) { return; }
  assert(false && "Expected the cabinet operation to fail");
}

static void TestFolder(const fs::path& root)
{
  const auto dir = root / u8"IRs für Gitarre";
  fs::create_directories(dir / "nested.wav");
  const auto one = dir / "Cab 1.wav", two = dir / "cab 2.WAV", ten = dir / "Cab 10.WaV";
  for (const auto& file : {one, two, ten, dir / ".ignore.wav", dir / "skip.mp3", dir / "nested.wav/child.wav"})
    WriteWav(file, 8192);
  fs::create_symlink(two, dir / "link.wav");
  std::ofstream(dir / "00.wav") << "invalid WAV";
  std::ofstream(dir / "Cab 3.wav") << "invalid WAV";
  cabinet::FolderView viewport;
  assert(viewport.First(0)==0 && viewport.Last(3)==3);
  viewport.Scroll(11,-.5f); viewport.Scroll(11,-.5f);
  assert(viewport.First(11)==1 && viewport.Last(11)==6);
  viewport.Scroll(11,-200); assert(viewport.First(11)==6);
  viewport.Scroll(11,1); assert(viewport.First(11)==5);
  viewport.GoTo(11,.5); assert(viewport.First(11)==3);
  viewport.Reveal(11,6); assert(viewport.First(11)==3);
  viewport.Reveal(11,2); assert(viewport.First(11)==1);
  viewport.Reveal(11,11); assert(viewport.First(11)==6);
  viewport.Reveal(11,6,true); assert(viewport.First(11)==3);
  viewport.Reveal(2,1); assert(viewport.First(2)==0 && viewport.Last(2)==2);
  cabinet::Folder folder;
  fs::path active;
  int attempts = 0;
  const auto load = [&](const fs::path& file) {
    ++attempts;
    std::vector<float> audio;
    double rate = 0;
    if (dsp::wav::Load(file.c_str(), audio, rate) != dsp::wav::LoadReturnCode::SUCCESS) return false;
    active = file;
    return true;
  };
  assert(!folder.CanStep() && !folder.Step(1, load));
  assert(folder.Open(dir / "", active, load));
  assert(active == one && attempts == 2 && folder.Position() == 1);
  assert(folder.Step(1, load) && active == two);
  assert(folder.Step(1, load) && active == ten && folder.Count() == 3);
  assert(folder.Step(1, load) && active == one);
  assert(folder.Step(-1, load) && active == ten);
  assert(folder.Step(-1, load) && active == two);
  // Reopening, cancelling or choosing an unusable directory must leave the sound alone.
  const int before = attempts;
  assert(folder.Open(dir, active, load) && active == two && attempts == before);
  const auto empty = root / "empty";
  fs::create_directory(empty);
  assert(!folder.Open(empty, active, load) && !folder.Open(root / "absent", active, load));
  std::ofstream(empty / "broken.wav") << "broken";
  assert(!folder.Open(empty, active, load) && folder.Directory() == dir && active == two);
  fs::remove(ten);
  assert(folder.Step(1, load) && active == one);
  fs::remove(two);
  assert(!folder.Step(-1, load) && active == one && !folder.CanStep() && folder.Count() == 1);
  // Selecting a factory cab keeps the last folder reachable. Selecting an
  // individual WAV directly anchors the arrows at that file.
  folder.Sync(root / "factory.wav");
  assert(folder.Step(-1, load) && active == one);
  const auto other = root / "other";
  fs::create_directory(other);
  WriteWav(other / "first.wav", 123);
  WriteWav(other / "last.wav", 234);
  folder.FollowFile(other / "last.wav");
  assert(folder.Position() == 2 && folder.Step(1, load) && active == other / "first.wav");
  std::cout << "Cabinet folder selection, ordering, both directions, wrap, invalid and missing files passed\n";
}

int main(int argc, char** argv)
{
  assert(argc == 2);
  const fs::path root(argv[1]);
  TestFolder(root);
  const auto inbox = root / "Inbox";
  fs::create_directory(inbox);
  const auto picked = inbox / "Cab QA.wav";
  const auto library = root / "first-container" / "Cabinets";
  WriteWav(picked, 16384);
  const auto hash = nam::sha256::Sha256File(picked);
  const auto first = cabinet::Import(picked, library);
  assert(first == std::string(cabinet::kPrefix) + hash + "/Cab QA.wav");
  assert(cabinet::Resolve(first, library) == library / hash / "Cab QA.wav");
  assert(cabinet::Import(picked, library) == first);
  fs::remove(picked);
  assert(ReadSample(first, library) == 0.5f);

  WriteWav(picked, -8192);
  const auto second = cabinet::Import(picked, library);
  assert(first != second);
  fs::remove(picked);
  const auto relocated = root / "new-container" / "Cabinets";
  fs::rename(library.parent_path(), relocated.parent_path());
  assert(!fs::exists(library));
  assert(ReadSample(first, relocated) == 0.5f && ReadSample(second, relocated) == -0.25f);

  std::string selected = second;
  std::ofstream(picked, std::ios::binary) << "This is not a WAV file";
  ExpectFailure([&] { selected = cabinet::Import(picked, relocated); });
  fs::resize_file(picked, cabinet::kMaxFileBytes + 1U);
  ExpectFailure([&] { selected = cabinet::Import(picked, relocated); });
  assert(selected == second && ReadSample(selected, relocated) == -0.25f);
  std::size_t directories = 0;
  for (const auto& entry : fs::directory_iterator(relocated))
  {
    assert(nam::sha256::IsLowerHexSha256(entry.path().filename().string()));
    ++directories;
  }
  assert(directories == 2);

  const auto unusual = inbox / u8"Grün:Cab?.WAV";
  WriteWav(unusual, 2048);
  assert(cabinet::Resolve(cabinet::Import(unusual, relocated), relocated).filename() == u8"Grün_Cab_.wav");
  assert(cabinet::SafeFilename(std::string(95, 'x') + u8"é.wav") == std::string(95, 'x') + ".wav");
  ExpectFailure([&] { cabinet::Resolve(std::string(cabinet::kPrefix) + hash + "/../escape.wav", relocated); });
  assert(cabinet::Resolve(picked.string(), relocated) == picked);
  assert(cabinet::Resolve("IRs/Desfire.wav", relocated) == "IRs/Desfire.wav");
  std::cout << "Cabinet import, duplicate names, Inbox removal, relocated recall and failure handling passed\n";
}
