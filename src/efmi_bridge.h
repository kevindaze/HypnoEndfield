#pragma once
#include <filesystem>
#include <fstream>
#include <sstream>
#include <regex>
#include <map>
#include <set>
#include <vector>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <iomanip>
#include <locale>
#include <cctype>
#include <array>
#include <cstdint>
#include <cstdlib>
namespace EfmiBridge {
inline std::string Utf8(const std::filesystem::path& p){auto s=p.u8string();return {s.begin(),s.end()};}
inline std::string Trim(std::string s){auto a=s.find_first_not_of(" \t\r\n");return a==s.npos?"":s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
inline std::string Lower(std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;}
inline bool Variable(const std::string& s){return std::regex_match(s,std::regex(R"(\$[A-Za-z_][A-Za-z_0-9]*)"));}
inline bool Uses(const std::string& text,const std::string& variable){auto at=text.find(variable);while(at!=text.npos){auto end=at+variable.size();if(end==text.size()||!(std::isalnum(static_cast<unsigned char>(text[end]))||text[end]=='_'))return true;at=text.find(variable,at+1);}return false;}
inline std::string MeshLabel(std::string name){auto dot=name.find('.');if(dot!=name.npos&&name.substr(0,dot).find('-')!=name.npos)name=name.substr(dot+1);if(name.ends_with("_copy"))name.resize(name.size()-5);return name;}
struct Control {std::string name,binding;float low=0,high=1,value=0;bool integer=false,dirty=false;};
struct Resource {std::string name,file,format;int stride=0;};
struct Mesh {std::string name,condition,section,resource,indexResource;uint64_t count=0,start=0;int64_t base=0;std::array<float,12> values{0,0,0,0,0,0,1,1,1,0,0,0};bool supported=false,dirty=false,hidden=false;std::string reason;};
struct Mod {std::filesystem::path file;std::string name,space;std::vector<Control> controls;std::vector<Mesh> meshes;std::map<std::string,Resource> resources;};
struct Scan {std::filesystem::path folder,efmiRoot;std::string reloadKey;std::vector<Mod> mods;std::vector<std::string> errors;std::filesystem::path bundledMods;};
inline std::string ReadFile(const std::filesystem::path& file){if(std::filesystem::file_size(file)>8388608)throw std::runtime_error("INI exceeds 8 MB");std::ifstream f(file,std::ios::binary);if(!f)throw std::runtime_error("INI unreadable");return {std::istreambuf_iterator<char>(f),{}};}
inline Mod Parse(const std::filesystem::path& file,const std::string& content,const std::filesystem::path& root){Mod mod;mod.file=file;mod.name=Utf8(file.parent_path().filename());std::istringstream stream(content);std::string line,section,comment,resource,indexResource;int pendingMesh=-1;std::vector<std::string> conditions;std::map<std::string,std::set<float>> numbers;std::set<std::string> meshes,continuous;
 static const std::regex drawObjectName(R"ini(^;\s*Draw\s+object\s+"([^"]+)"\s*:\s*$)ini",std::regex::icase);
 static const std::regex declaration(R"(^global\s+persist\s+(\$[A-Za-z_][A-Za-z_0-9]*)\s*=\s*([-+0-9.eE]+)\s*$)",std::regex::icase);
 static const std::regex meshName(R"(\[mesh:([^\]]+)\])");
 static const std::regex drawName(R"(^;\s*Draw\s+Component\s+(\d+)(?:\s+(.+))?$)",std::regex::icase);
 auto isIdentStart=[](unsigned char c){return std::isalpha(c)||c=='_';};
 auto isIdentChar=[](unsigned char c){return std::isalnum(c)||c=='_';};
 auto parseFloatAt=[](const std::string& s,size_t pos,float& out,size_t& end)->bool{
  if(pos>=s.size())return false;
  const char* start=s.c_str()+pos;
  char* finish=nullptr;
  float v=std::strtof(start,&finish);
  if(finish==start||!std::isfinite(v))return false;
  out=v;end=size_t(finish-s.c_str());return true;
 };
 auto isNonLod0Cond=[&]()->bool{
  for(const auto& c:conditions){
   const auto lc=Lower(c);
   if(lc.find("$lod_level")==lc.npos&&lc.find("$lod_detected")==lc.npos)continue;
   if(lc.find("== 0")!=lc.npos||lc.find("==0")!=lc.npos){
    if(lc.starts_with("else ("))return true;
    continue;
   }
   return true;
  }
  return false;
 };
 auto isNonDefaultVariantCond=[&]()->bool{
  for(const auto& c:conditions){
   const auto lc=Lower(c);
   if(lc.starts_with("else ("))continue;
   if((lc.find("$body_set")!=lc.npos||lc.find("$bodysize")!=lc.npos)&&
      lc.find("== 0")==lc.npos&&lc.find("==0")==lc.npos&&lc.find("<= ")==lc.npos)return true;
  }
  return false;
 };
 bool inKeySection=false;
 int pendingVariantMesh=-1;
 while(std::getline(stream,line)){line=Trim(line);if(line.starts_with("\xef\xbb\xbf"))line.erase(0,3);if(line.empty())continue;std::smatch match;
 if(line.starts_with("[")){section=line;inKeySection=Lower(section).starts_with("[key");conditions.clear();resource.clear();indexResource.clear();pendingMesh=-1;pendingVariantMesh=-1;comment.clear();if(section.starts_with("[Resource")){auto name=section.substr(1,section.size()-2);mod.resources[name].name=name;}continue;}
 if(line.starts_with(";")){std::string name;if((line.find("[mesh:")!=line.npos&&std::regex_search(line,match,meshName))||(line.find("Draw")!=line.npos&&std::regex_match(line,match,drawObjectName)))name=match[1];else if(line.find("Component")!=line.npos&&std::regex_match(line,match,drawName))name="Component "+match[1].str()+(match[2].matched?" / "+Trim(match[2].str()):"");if(!name.empty()){if(meshes.insert(name).second){std::string condition;for(auto& c:conditions){if(!condition.empty())condition+=" && ";condition+=c;}mod.meshes.push_back({name,condition,section,resource,indexResource});pendingMesh=int(mod.meshes.size())-1;pendingVariantMesh=-1;}}else comment=Trim(line.substr(1));continue;}
 if((line.starts_with("n")||line.starts_with("N"))&&Lower(line).starts_with("namespace")){auto pos=line.find('=');if(pos!=line.npos)mod.space=Trim(line.substr(pos+1));}
 auto semi=line.find(';');if(semi!=line.npos)line=Trim(line.substr(0,semi));
 if(line.empty())continue;
 if(line[0]=='$'&&(line.find('+')!=line.npos||line.find('*')!=line.npos||line.find('/')!=line.npos)){
  size_t p=1;while(p<line.size()&&isIdentChar(static_cast<unsigned char>(line[p])))++p;
  size_t q=p;while(q<line.size()&&(line[q]==' '||line[q]=='\t'))++q;
  if(p>1&&q<line.size()&&line[q]=='='&&(q+1>=line.size()||line[q+1]!='='))continuous.insert(line.substr(0,p));
 }
 const auto lowLine=Lower(line);
 if(lowLine.starts_with("if "))conditions.push_back(line.substr(3));else if(lowLine.starts_with("elif ")){if(!conditions.empty())conditions.pop_back();conditions.push_back(line.substr(5));}else if(lowLine.starts_with("else if ")){if(!conditions.empty())conditions.pop_back();conditions.push_back(line.substr(8));}else if(lowLine=="else"){if(!conditions.empty())conditions.back()="else ("+conditions.back()+")";}else if(lowLine=="endif"&&!conditions.empty())conditions.pop_back();
 if(section.starts_with("[Resource")){auto split=line.find('=');if(split!=line.npos){auto key=Lower(Trim(line.substr(0,split))),value=Trim(line.substr(split+1));auto& r=mod.resources[section.substr(1,section.size()-2)];if(key=="filename")r.file=value;if(key=="format")r.format=value;if(key=="stride")try{r.stride=std::stoi(value);}catch(...){}}}
 if(line.starts_with("ib ")||line.starts_with("ib=")){if(indexResource.empty()||!isNonLod0Cond()){auto split=line.find('=');if(split!=line.npos)indexResource=Trim(line.substr(split+1));if(Lower(indexResource).starts_with("ref "))indexResource=Trim(indexResource.substr(4));}}
 if((pendingMesh>=0||pendingVariantMesh>=0)&&(line.starts_with("drawindexedinstanced")||line.starts_with("drawindexed"))){
  const int targetIdx=pendingMesh>=0?pendingMesh:pendingVariantMesh;
  const bool preferReplace=pendingMesh>=0||!isNonDefaultVariantCond();
  if(preferReplace){
   auto split=line.find('=');if(split!=line.npos){std::vector<std::string> args;std::istringstream in(line.substr(split+1));std::string value;while(std::getline(in,value,','))args.push_back(Trim(value));bool instanced=line.starts_with("drawindexedinstanced");try{auto& m=mod.meshes[targetIdx];m.count=std::stoull(args.at(0));m.start=std::stoull(args.at(instanced?2:1));m.base=std::stoll(args.at(instanced?3:2));if(!conditions.empty()){std::string condition;for(auto& c:conditions){if(!condition.empty())condition+=" && ";condition+=c;}m.condition=std::move(condition);}}catch(...){}}
  }
  if(pendingMesh>=0){pendingVariantMesh=isNonDefaultVariantCond()?pendingMesh:-1;pendingMesh=-1;}
  else if(preferReplace){pendingVariantMesh=-1;}
 }
 if(line.starts_with("vb0")){if(resource.empty()||!isNonLod0Cond()){auto pos=line.find('=');if(pos!=line.npos)resource=Trim(line.substr(pos+1));if(Lower(resource).starts_with("ref "))resource=Trim(resource.substr(4));}}
 if((line[0]=='g'||line[0]=='G')&&std::regex_match(line,match,declaration)){try{float value=std::stof(match[2]);if(!std::isfinite(value))continue;std::string binding=match[1];auto lower=Lower(binding);if(lower.starts_with("$mfwide_")&&!lower.starts_with("$mfwide_wing_"))continue;if(lower.find("version")!=lower.npos||lower.find("first_run")!=lower.npos)continue;Control c;c.binding=binding;c.name=comment.empty()?binding:comment;c.value=value;mod.controls.push_back(c);numbers[binding].insert(value);}catch(...){}}
 if(line.find('$')!=line.npos){
  for(size_t i=0;i<line.size();++i){
   if(line[i]!='$'||i+1>=line.size()||!isIdentStart(static_cast<unsigned char>(line[i+1])))continue;
   size_t endId=i+2;while(endId<line.size()&&isIdentChar(static_cast<unsigned char>(line[endId])))++endId;
   size_t p=endId;while(p<line.size()&&(line[p]==' '||line[p]=='\t'))++p;
   size_t opLen=0;
   if(p+1<line.size()&&((line[p]=='='&&line[p+1]=='=')||(line[p]=='!'&&line[p+1]=='=')||(line[p]=='>'&&line[p+1]=='=')||(line[p]=='<'&&line[p+1]=='=')))opLen=2;
   else if(p<line.size()&&(line[p]=='='||line[p]=='>'||line[p]=='<'))opLen=1;
   if(opLen){
    size_t vp=p+opLen;while(vp<line.size()&&(line[vp]==' '||line[vp]=='\t'))++vp;
    float val=0;size_t vEnd=0;
    if(parseFloatAt(line,vp,val,vEnd))numbers[line.substr(i,endId-i)].insert(val);
   }
   i=endId-1;
  }
  if(inKeySection&&line[0]=='$'){
   size_t endId=1;while(endId<line.size()&&isIdentChar(static_cast<unsigned char>(line[endId])))++endId;
   size_t p=endId;while(p<line.size()&&(line[p]==' '||line[p]=='\t'))++p;
   if(endId>1&&p<line.size()&&line[p]=='='&&(p+1>=line.size()||line[p+1]!='=')){
    const auto binding=line.substr(0,endId);
    std::istringstream vals(line.substr(p+1));std::string tok;
    while(std::getline(vals,tok,',')){tok=Trim(tok);if(tok.empty())continue;float v=0;size_t e=0;if(parseFloatAt(tok,0,v,e)&&e==tok.size())numbers[binding].insert(v);}
   }
  }
 }
 }
 for(auto& c:mod.controls){auto& n=numbers[c.binding];c.low=*n.begin();c.high=*n.rbegin();if(c.low==c.high){c.low=std::min(0.f,c.value);c.high=std::max(1.f,c.value);}c.integer=!continuous.contains(c.binding)&&std::all_of(n.begin(),n.end(),[](float v){return std::floor(v)==v;});}
 if(mod.space.empty()&&!root.empty()){
  auto relative=file.lexically_relative(root);
  auto bundledRelative=file.lexically_relative((root/"../../mod").lexically_normal());
  const bool bundled=root.filename()=="efmi"&&root.parent_path().filename()=="runtime"
   &&!bundledRelative.empty()&&*bundledRelative.begin()!="..";
  if(!relative.empty()&&(*relative.begin()!=".."||bundled)){
   mod.space=Utf8(relative);
   std::replace(mod.space.begin(),mod.space.end(),'/','\\');
  }
 }
 // Missing exported mesh names: retain resource sections as unidentified components.
 if(mod.meshes.empty()){std::istringstream in(content);while(std::getline(in,line)){line=Trim(line);if(line.starts_with("[Resource")&&line.find("Position")!=line.npos)mod.meshes.push_back({line,"","",line});}}
 return mod;}
template<class LoadMod>
Scan Discover(const std::filesystem::path& requested, LoadMod load){Scan result;result.folder=std::filesystem::weakly_canonical(requested);if(!std::filesystem::is_directory(result.folder))throw std::runtime_error("Selected folder does not exist");for(auto p=result.folder;!p.empty();){
  auto bundled=p.parent_path()/"runtime"/"efmi";
  if(Lower(Utf8(p.filename()))=="mod"&&std::filesystem::is_regular_file(bundled/"d3dx.ini")){
   result.efmiRoot=std::filesystem::weakly_canonical(bundled);
   result.bundledMods=p;
   break;
  }
  if(std::filesystem::is_regular_file(p/"d3dx.ini")){result.efmiRoot=p;break;}
  auto parent=p.parent_path();if(parent==p)break;p=parent;
 }
 if(!result.efmiRoot.empty()){
  auto text=ReadFile(result.efmiRoot/"d3dx.ini");std::smatch m;
  if(std::regex_search(text,m,std::regex(R"((?:^|\n)\s*reload_config\s*=\s*([^\r\n;]+))")))result.reloadKey=Trim(m[1]);
 }
 std::error_code ec;int files=0;std::vector<std::filesystem::path> paths;
 for(auto it=std::filesystem::recursive_directory_iterator(result.folder,std::filesystem::directory_options::skip_permission_denied,ec);it!=std::filesystem::recursive_directory_iterator();it.increment(ec)){if(ec){result.errors.push_back(ec.message());ec.clear();continue;}if(it.depth()>12||it->is_symlink()||(Lower(Utf8(it->path().filename())).starts_with("disabled")||Lower(Utf8(it->path().filename())).starts_with("bem.generated"))){if(it->is_directory())it.disable_recursion_pending();continue;}if(++files>12000)throw std::runtime_error("Too many files; select a smaller mod folder");if(Lower(Utf8(it->path().extension()))==".ini"&&!Lower(Utf8(it->path().filename())).starts_with("bem.external"))paths.push_back(it->path());}
 std::sort(paths.begin(),paths.end());for(auto& file:paths){try{auto mod=load(file,result.efmiRoot);if(!mod.controls.empty()||!mod.meshes.empty())result.mods.push_back(std::move(mod));}catch(const std::exception& e){result.errors.push_back(Utf8(file.filename())+": "+e.what());}}
 return result;}
inline Scan Discover(const std::filesystem::path& requested){
 return Discover(requested,[](const auto& file,const auto& root){return Parse(file,ReadFile(file),root);});
}
inline std::filesystem::path OutputPath(const Scan& scan){if(scan.efmiRoot.empty())throw std::runtime_error("Cannot locate EFMI d3dx.ini");auto root=scan.bundledMods.empty()?scan.efmiRoot/"Mods":scan.bundledMods;auto path=scan.folder/"BEM.ExternalControls.ini";auto relative=path.lexically_relative(root);if(relative.empty()||*relative.begin()=="..")throw std::runtime_error("Bridge must be inside the EFMI mod directory");return path;}
inline constexpr char Marker[]="; BEM EXTERNAL CONTROLS v1";
inline std::string Generate(const Scan& scan){std::ostringstream out;out.imbue(std::locale::classic());out<<Marker<<"\n; Generated by BEM. Original mod files are unchanged.\n; Reload EFMI configuration to apply.\n\n[Constants]\n";int count=0;
 for(auto& mod:scan.mods){if(mod.space.empty()||mod.space.find_first_of("\r\n[];=$")!=mod.space.npos)throw std::runtime_error("Invalid EFMI namespace");auto fresh=Parse(mod.file,ReadFile(mod.file),scan.efmiRoot);if(fresh.space!=mod.space)throw std::runtime_error("Mod namespace changed; scan again");for(auto& c:mod.controls)if(c.dirty){if(!Variable(c.binding)||!std::isfinite(c.value)||c.value<c.low||c.value>c.high||(c.integer&&std::floor(c.value)!=c.value))throw std::runtime_error("Invalid external parameter");if(std::none_of(fresh.controls.begin(),fresh.controls.end(),[&](auto& f){return f.binding==c.binding;}))throw std::runtime_error("Mod parameter changed; scan again");out<<"post $\\"<<mod.space<<"\\"<<c.binding.substr(1)<<" = "<<std::setprecision(9)<<c.value<<"\n";++count;}}
 if(!count)throw std::runtime_error("Adjust a parameter before writing bridge");return out.str();}
inline void Owned(const std::filesystem::path& path){if(std::filesystem::exists(path)&&!ReadFile(path).starts_with(Marker))throw std::runtime_error("Bridge filename is occupied by another file");}
}
